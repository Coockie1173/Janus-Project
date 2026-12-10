#!/usr/bin/env python3
#a modpack of the levels of an older build of the game (its _bin_wii folder): each level's files
#copied with hashes of their own, so they come on top of the game's levels and don't take their place
#
#    tools/beta_levels.py BIN_WII_FOLDER PACK_FOLDER
#
#files load each other by hash with a trigger of type 0x3E (d0 the file, d1 050000xx): an mt_
#(triggers, the hash a level is started by) loads its mg_ (geometry), an mg_ its md_. the old build
#has the game's hashes for them and other contents, so each file gets a new hash and the loads are
#pointed at the new ones. an mt_ also names itself (level change triggers, script events) at every
#4 aligned place its hash is at; in mg_ and md_ the same 4 bytes turn up in mesh data too, so there
#only the header and the loads change
#
#Airfield and Railyard are the old build's mt_ with what it loads. Facility part 2 is its mg_ alone
#with an mt_ hash (it has a spawn point and loads nothing). a level of more than one map gives each a
#part by its hash's kind (fn_8027D1A0, the kinds at 8072C6E0 and 8072C720): the first of geometry's
#(018B, 01A1, 01A3) is drawn as the world and only its load triggers work (805F5654: one kind of
#trigger), the first of a level's (0181, 01A0, 01A2) has all its triggers, the others six kinds
#(805F5694). with no geometry among them it copies from in front of its list: AddMap of file 0, a
#crash. Facility's mg_ isn't loaded by the old build's mt_facility (another file, with its own
#geometry), so it gets an mt_ above it: the old build's empty mg_statuepark, one load trigger.
#Statue Park's and Zukovsky's worlds are in their mt_ (zones, placed entities), their mg_ and md_
#are empty: an mt_ that loads itself is a level of one map, drawn and with all its triggers
#
#
#the first person cutscenes (type 2, OB_Cutscene) never give the player back: e0 is an animscript
#the start (fn_8003C3F0) makes an actor of, it takes the camera and arms and isn't let go when it's
#deleted. every one is made a relay: e0 goes, d1 gets 0x50008 (its update, fn_8003C130, returns 0,
#done, before the actor is started, and bit 8 leaves the cutscene byte 806EB6C8 alone, the guards
#wait while it's set) and game flag 2, so on waking (in range or sent enable) the world's update
#sends d15 to links 0..6 the once. the actor sent the links its own messages, so a d15 of none
#becomes enable (0x22), what these levels start a cutscene with: endings' links are level changes
#
#the multiplayer maps are an mpt_ for each gamemode (fdm Conflict, tdm Team Conflict) that loads the
#map's mpg_ (geometry, loads nothing): mg_ in the pack's folder, an mt_ in each gamemode's folder
import struct
import sys
from pathlib import Path

GEOM = b'GEOM'
LOAD = b'\x05\0\0' #a load trigger's d1 (05000000, the maps' 050000xx), behind its d0
PREFIX = 'beta_'

#a level: its name and its files from the one it starts with down, each the old build's file and its
#new hash and the name it gets in the pack ({} beta_<name>). the first has the level's hash
LEVELS = [
	('airfield', [('mt_airfield', 'mt_{}', 0x0181BE01), ('mg_airfield', 'mg_{}', 0x018BBE01), ('md_airfield', 'md_{}', 0x0183BE01)]),
	('facility', [('WRAPPER', 'mt_{}', 0x0181BE02), ('mg_facility', 'mg_{}', 0x018BBE02), ('md_facility', 'md_{}', 0x0183BE02)]),
	('facility02', [('mg_facility02', 'mt_{}', 0x0181BE03)]),
	('railyard', [('mt_railyard', 'mt_{}', 0x0181BE04), ('mg_railyard', 'mg_{}', 0x018BBE04), ('md_railyard', 'md_{}', 0x0183BE04)]),
	('statuepark', [('mt_statuepark', 'mt_{}', 0x0181BE05)]),
	('zukovskys', [('mt_zukovskys', 'mt_{}', 0x0181BE06)]),
	#its world is entities placed by mt_dubai's own map too (mt_ra_dubai is a test of a roof, a level of its own)
	('dubai', [('mt_dubai', 'mt_{}', 0x0181BE07)]),
]
#spawn points made entrance 1, the one a mission starts at: the file and the trigger. mt_dubai has
#none, it starts at 0 (a room of level change pads to the sections, entrance 10 to 130); its spawn
#has d3 0 (the others have none) and no d0, so that place is d0 1 then
ENTRANCE_ONE = { 'mt_dubai': 0 }
#the levels that load themselves: the empty file their mt_ loads, it loads the mt_ again
ITSELF = { 'statuepark': 0x018B0011, 'zukovskys': 0x018B0007 }
#links changed in triggers: the file, the trigger by its values (every one, in order), the link's bit
#and the trigger it goes to then (None: none). the old build's levels start with a range trigger on
#the spawn point that starts a script trigger (type 2): the opening, a cutscene with a quick time
#event, which here never gives the player back (stuck, without a gun, shot by the guards). the range
#trigger goes to what the script would have started instead: Airfield's 256 to 167 (four guards' and
#a thing's triggers, without them invisible), Statue Park's 567 to 592; Zukovsky's script starts nothing
LINKS = [
	('mt_beta_airfield', [0x14, 0x11, 0x42000000, 0x41080022, 255, 0x20], 16, 167),
	('mt_beta_statuepark', [0x14, 0x11, 0x42000000, 0x41080000, 589, 691, 4], 16, 592),
	('mt_beta_zukovskys', [0x14, 0x11, 0x42000000, 0x41080022, 90], 16, None),
]
#map, the new hashes' low half: mg_ and Conflict's mt_ that, Team Conflict's +0x10
MAPS = [('archives', 0xBE11), ('facility', 0xBE12), ('railyard', 0xBE13), ('statpark', 0xBE14), ('zukovsky', 0xBE15)]
MODES = [('fdm', 'conflict', 0), ('tdm', 'team_conflict', 0x10)]
KIND = { 'mt': 0x01810000, 'mg': 0x018B0000, 'md': 0x01830000 }
CUTSCENE = 2 #the trigger type of the first person cutscenes
QUIET = 0x50008 #d1's bits: done at once, the cutscene byte left alone
NONE, ENABLE = 0x41080000, 0x41080022 #d15: no message, enable
WRAPPER = 'mg_statuepark' #an mt_ for the levels without one of the old build's that loads their geometry


def be32(b, at):
	return struct.unpack_from('>I', b, at)[0]


def places(b, value, aligned=True):
	v = struct.pack('>I', value)
	out, at = [], b.find(v)
	while at >= 0:
		if not aligned or at % 4 == 0: out.append(at)
		at = b.find(v, at + 1)
	return out


def put(b, at, value):
	b[at:at + 4] = struct.pack('>I', value)


def loads(b, old):
	#the load triggers' d0 of a file: the hash with 05000000 behind it
	return [at for at in places(b, old) if b[at + 4:at + 7] == LOAD]


def rel(b, at):
	v = struct.unpack_from('>i', b, at)[0]
	return at + v if v else None


def trigger_header(b):
	#the first map's (+0x58): a count, the list (a pointer and a link a trigger), scripts, types (16 bytes each)
	return rel(b, be32(b, rel(b, 0x74) + 8) + 0x58)


def trigger_record(b, index):
	triggers = trigger_header(b)
	if index >= be32(b, triggers): raise SystemExit(f'no trigger {index}')
	return rel(b, rel(b, triggers + 4) + index * 8)


def quiet_cutscenes(b):
	#every type 2 trigger a relay (the header's comment): its values taken out in bit order, changed, put back
	triggers = trigger_header(b)
	types = rel(b, triggers + 12)
	done = []
	for index in range(be32(b, triggers)):
		at = trigger_record(b, index)
		if be32(b, types + 16 * struct.unpack_from('>H', b, at)[0]) != CUTSCENE: continue
		flags = be32(b, at + 8)
		values = {bit: be32(b, at + 0x30 + 4 * k) for k, bit in enumerate(i for i in range(32) if flags >> i & 1)}
		if 24 not in values: raise SystemExit(f'cutscene {index}: no animscript')
		del values[24]
		values[1] = values.get(1, 0) | QUIET
		if values.get(15, NONE) == NONE: values[15] = ENABLE
		if len(values) > bin(flags).count('1'): raise SystemExit(f'cutscene {index}: no room')
		words = [values[bit] for bit in sorted(values)]
		b[at + 0x30:at + 0x30 + 4 * bin(flags).count('1')] = struct.pack(f'>{len(words)}I', *words) + bytes(4 * (bin(flags).count('1') - len(words)))
		put(b, at + 8, sum(1 << bit for bit in values))
		put(b, at + 4, be32(b, at + 4) | 2)
		done.append(index)
	return done


def entrance_one(b, index):
	at = trigger_record(b, index)
	flags = be32(b, at + 8)
	if flags & 1 or not flags & 8: raise SystemExit(f'trigger {index}: flags {flags:08X}')
	d3 = at + 0x30 + 4 * bin(flags & 7).count('1')
	if be32(b, d3) != 0: raise SystemExit(f'trigger {index}: d3 {be32(b, d3):08X}')
	values = b[at + 0x30:d3] + b[d3 + 4:at + 0x30 + 4 * bin(flags).count('1')]
	put(b, at + 8, (flags & ~8) | 1)
	b[at + 0x30:at + 0x30 + len(values) + 4] = struct.pack('>I', 1) + values
	return at


def relink(b, values, bit, to):
	#a trigger's values follow its header (0x30) in the order of the bits of the word at +8 that
	#says which it has. a link that goes: its bit and value go, the ones behind it move up, the
	#record's end is left 0
	pattern = b''.join(struct.pack('>I', v) for v in values)
	at = b.find(pattern)
	if at < 0 or b.find(pattern, at + 1) >= 0: raise SystemExit(f'no one trigger with the values {values}')
	head = at - 0x30
	flags = be32(b, head + 8)
	if bin(flags).count('1') != len(values) or not flags >> bit & 1: raise SystemExit(f'trigger at {head:X}: flags {flags:08X}')
	k = bin(flags & ((1 << bit) - 1)).count('1')
	if to is not None:
		put(b, at + 4 * k, to)
		return head
	put(b, head + 8, flags & ~(1 << bit))
	b[at + 4 * k:at + 4 * len(values)] = b[at + 4 * (k + 1):at + 4 * len(values)] + bytes(4)
	return head


def main():
	if len(sys.argv) != 3:
		print('tools/beta_levels.py BIN_WII_FOLDER PACK_FOLDER')
		return 1
	src, dst = Path(sys.argv[1]), Path(sys.argv[2])
	dst.mkdir(parents=True, exist_ok=True)
	for name, chain in LEVELS:
		level = chain[0][2]
		files = []
		for source, out, new in chain:
			b = bytearray((src / ((WRAPPER if source == 'WRAPPER' else source) + '.edb')).read_bytes())
			if b[:4] != GEOM: raise SystemExit(f'{source}.edb is no .edb')
			files.append((source, out, be32(b, 4), new, b))
		changes = []
		for i, (source, out, old, new, b) in enumerate(files):
			put(b, 4, new)
			if source.startswith('mt_'): #names itself: the level
				for at in places(b, old): put(b, at, level); changes.append(f'{source} +{at:X} itself')
			if name in ITSELF:
				found = loads(b, ITSELF[name])
				if len(found) != 1: raise SystemExit(f'{source}: {len(found)} loads of {ITSELF[name]:08X}')
				put(b, found[0], level); changes.append(f'{source} +{found[0]:X} loads itself')
			if source in ENTRANCE_ONE:
				changes.append(f'{source} trigger {ENTRANCE_ONE[source]} at +{entrance_one(b, ENTRANCE_ONE[source]):X} entrance 1')
			if i + 1 < len(files):
				under = files[i + 1]
				#the wrapper's one load is of something else, the others' of the file under them
				found = [at for at in range(8, len(b) - 8, 4) if b[at + 4:at + 7] == LOAD and b[at] == 1] if source == 'WRAPPER' else loads(b, under[2])
				if len(found) != 1: raise SystemExit(f'{source}: {len(found)} loads of {under[0]}')
				put(b, found[0], under[3]); changes.append(f'{source} +{found[0]:X} loads {under[0]}')
		for source, out, old, new, b in files:
			for file, values, bit, to in LINKS:
				if file == out.format(PREFIX + name):
					head = relink(b, values, bit, to)
					changes.append(f'{source} trigger at +{head:X} link {bit - 16} ' + (f'to {to}' if to is not None else 'taken out'))
			if out.startswith('mt_'):
				quiet = quiet_cutscenes(b)
				if quiet: changes.append(f'{source} cutscene(s) {", ".join(map(str, quiet))} relays')
			path = dst / (out.format(PREFIX + name) + '.edb')
			path.write_bytes(b)
			print(f'{path.name} ({WRAPPER if source == "WRAPPER" else source}): {old:08X} -> {new:08X}')
		print(f'  {len(changes)} reference(s): ' + ', '.join(changes))
	for name, low in MAPS:
		geometry = bytearray((src / f'mpg_{name}.edb').read_bytes())
		gold, gnew = be32(geometry, 4), KIND['mg'] | low
		put(geometry, 4, gnew)
		out = dst / f'mg_{PREFIX}mp_{name}.edb'
		out.write_bytes(geometry)
		print(f'{out.name} (mpg_{name}): {gold:08X} -> {gnew:08X}')
		for ending, folder, add in MODES:
			b = bytearray((src / f'mpt_{name}_{ending}.edb').read_bytes())
			old, new = be32(b, 4), KIND['mt'] | (low + add)
			for at in places(b, old): put(b, at, new)
			found = loads(b, gold)
			if len(found) != 1: raise SystemExit(f'mpt_{name}_{ending}: {len(found)} loads of its mpg_')
			put(b, found[0], gnew)
			(dst / folder).mkdir(exist_ok=True)
			out = dst / folder / f'mt_{PREFIX}mp_{name}.edb'
			out.write_bytes(b)
			print(f'  {folder}/{out.name} (mpt_{name}_{ending}): {old:08X} -> {new:08X}, +{found[0]:X} loads mg_')
	return 0


if __name__ == '__main__':
	sys.exit(main())
