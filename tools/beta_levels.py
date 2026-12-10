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
#Airfield, Railyard, Statue Park and Zukovsky's are the old build's mt_ with what it loads. Facility
#part 2 is its mg_ alone with an mt_ hash (it has a spawn point and loads nothing). Facility's mg_
#isn't loaded by the old build's mt_facility (another file, with its own geometry), and a level of
#more than one map wants one of geometry's kind among them (fn_8027D1A0 puts it second, and with
#none copies from in front of its list: AddMap of file 0, a crash), so it gets an mt_ above it: the
#old build's empty mg_statuepark, which is just one load trigger, loading it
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
	#its geometry is in mt_ (the map's zones), its mg_ and md_ are empty: mt_ gets a geometry hash, under a wrapper
	('statuepark', [('WRAPPER', 'mt_{}', 0x0181BE05), ('mt_statuepark', 'mg_{}', 0x018BBE05), ('mg_statuepark', 'mg_{}_empty', 0x018BBE35), ('md_statuepark', 'md_{}', 0x0183BE05)]),
	#no geometry anywhere: its mt_ has no zones, mg_ and md_ are empty
	('zukovskys', [('mt_zukovskys', 'mt_{}', 0x0181BE06), ('mg_zukovskys', 'mg_{}', 0x018BBE06), ('md_zukovskys', 'md_{}', 0x0183BE06)]),
]
#links taken out of triggers: the file, the trigger by its values (every one, in order) and the link's bit.
#Airfield's start: range trigger 256 on the spawn point starts script trigger 255, the old build's
#opening (two quick time events), which here never gives the player back: stuck, without a gun, shot
#by the guards. without it the level starts in the hangar like any other entrance
UNLINKS = [('mt_beta_airfield', [0x14, 0x11, 0x42000000, 0x41080022, 255, 0x20], 16)]
#map, the new hashes' low half: mg_ and Conflict's mt_ that, Team Conflict's +0x10
MAPS = [('archives', 0xBE11), ('facility', 0xBE12), ('railyard', 0xBE13), ('statpark', 0xBE14), ('zukovsky', 0xBE15)]
MODES = [('fdm', 'conflict', 0), ('tdm', 'team_conflict', 0x10)]
KIND = { 'mt': 0x01810000, 'mg': 0x018B0000, 'md': 0x01830000 }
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


def unlink(b, values, bit):
	#a trigger's values follow its header (0x30) in the order of the bits of the word at +8 that
	#says which it has: the value goes, the ones behind it move up, the record's end is left 0
	pattern = b''.join(struct.pack('>I', v) for v in values)
	at = b.find(pattern)
	if at < 0 or b.find(pattern, at + 1) >= 0: raise SystemExit(f'no one trigger with the values {values}')
	head = at - 0x30
	flags = be32(b, head + 8)
	if bin(flags).count('1') != len(values) or not flags >> bit & 1: raise SystemExit(f'trigger at {head:X}: flags {flags:08X}')
	k = bin(flags & ((1 << bit) - 1)).count('1')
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
			if i + 1 < len(files):
				under = files[i + 1]
				#the wrapper's one load is of something else, the others' of the file under them
				found = [at for at in range(8, len(b) - 8, 4) if b[at + 4:at + 7] == LOAD and b[at] == 1] if source == 'WRAPPER' else loads(b, under[2])
				if len(found) != 1: raise SystemExit(f'{source}: {len(found)} loads of {under[0]}')
				put(b, found[0], under[3]); changes.append(f'{source} +{found[0]:X} loads {under[0]}')
		for source, out, old, new, b in files:
			for file, values, bit in UNLINKS:
				if file == out.format(PREFIX + name): changes.append(f'{source} trigger at +{unlink(b, values, bit):X} loses link {bit - 16}')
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
