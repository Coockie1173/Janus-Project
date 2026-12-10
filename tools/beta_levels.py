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
#wait while it's set). what the animscript did besides the camera, its events (cmd 11), is done
#instead: 16000060 sends a message to a link (49010000 + the link), 16000110 starts one, 16000147
#sets a flag. when that is one message to every link, game flag 2 and d15 do it (on waking the
#world's update, fn_8027D880, sends d15 to links 0..6 the once). else the trigger gets a script
#(e2, in e0's place) of its own, OnCreate, run as it goes off (fn_80023CB0): the sends (0x43) and
#flags (0x35) in the animscript's order. a script runs on the next tick but goes with its trigger
#going off (fn_80023E60), so that one keeps d1 bit 8 only: on for good, its start (without e0 or a
#movie) doing nothing. those go behind the file with a script table that has
#them too (the header's sizes and its section's end grow), so not into a file of parts loaded on
#their own (Statue Park's: its two only enable their link)
#
#the old build marks a ladder's pieces 0x20 and its top 0x40, the game 0x1000 and 0x100 (eurochef's
#edges.rs reads them: an entity's variant 6, edges a short of flags each, polygons the same), and
#writes a piece the other way round, with the way it looks where the game has the way its top runs
#(rung()): stuck on it. every file's are made the game's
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
	#Severnaya's main file (0101, a kind no map list of the game has): a level alone, its world in its own map
	('severnaya', [('m_sev_main', 'mt_{}', 0x0181BE08)]),
]
#spawn points made entrance 1, the one a mission starts at: the file and the trigger. mt_dubai has
#none, it starts at 0 (a room of level change pads to the sections, entrance 10 to 130); its spawn
#has d3 0 (the others have none) and no d0, so that place is d0 1 then
ENTRANCE_ONE = { 'mt_dubai': 0 }
#spawn points made entrance 1 in place of their pose (d6, no_poses): m_sev_main's start (5, entrance 0,
#its script sends 0x7D to 22, whose script is the opening, the phone call) has no room for a d0 else.
#the start a mission is placed at has to be the one whose script runs: the game only runs a start's
#script when its d0 is the entrance (fn_801755A0), and posts to the first start (fn_8003F1A0)
ENTRANCE_POSED = { 'm_sev_main': 5 }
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
OLD_RUNG, RUNG, OLD_TOP, TOP = 0x20, 0x1000, 0x40, 0x100 #a ladder's piece's and top's flags: the old build's, the game's
CUTSCENE = 2 #the trigger type of the first person cutscenes
PHONE = 57 #a phone call ([E] Answer Phone): the old build's never ends, made a relay like a cutscene
SPAWN = 28 #the player's start; its d6 0x09xxxxxx names a pose to start in (the old build's Severnaya)
QUIET = 0x50008 #d1's bits: done at once, the cutscene byte left alone
ALIVE = 0x8 #d1's bits of one with a script: on for good (its start without e0 does nothing), the byte left alone
NONE = 0x41080000 #d15: no message (a message's start, 0, can't be sent as d15)
SEND, START, FLAG = 0x16000060, 0x16000110, 0x16000147 #an animscript's events: a message to, start, a flag
LINK = 0x49010000 #an event's target: + the link (8 the trigger itself)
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


def textures(b):
	#where the textures' data starts: the header's texture list (0xB8: a count, rel; 0x1C a row, +8 the place)
	count, at = struct.unpack_from('>h', b, 0xB8)[0], rel(b, 0xBC)
	return min((be32(b, at + 0x1C * i + 8) for i in range(count)), default=len(b)) if at and count > 0 else len(b)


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


def rung(b, at, tops):
	#a ladder's piece as the game's are (eurochef's geomap.rs writes them): +4 the way its top runs
	#(the old build has the way it looks there, the top runs up x it), its corners the bottom and the
	#top of the top's end, then of its start (the old build's go the other way round), each with two
	#shorts (0 or 0x3F) where the old build has rubbish, and both sides and the bottom open
	if b[at] != 4: raise SystemExit(f'a ladder piece of {b[at]} corners at +{at:X}')
	nx, ny, nz = struct.unpack_from('>3f', b, at + 4)
	along = (-nz, 0.0, nx)
	corners = [struct.unpack_from('>3f', b, at + 16 * k) for k in range(1, 5)]
	side = lambda p: p[0] * along[0] + p[2] * along[2]
	low, high = min(p[1] for p in corners), max(p[1] for p in corners)
	start, end = min(corners, key=side), max(corners, key=side)
	pick = lambda s, y: min(corners, key=lambda p: abs(side(p) - side(s)) + abs(p[1] - y))
	order = [pick(end, low), pick(end, high), pick(start, high), pick(start, low)]
	if len(set(order)) != 4: raise SystemExit(f'a ladder piece at +{at:X} that isn\'t upright')
	#its top where a ladder top is just above it, as the game's are (Dubai's stops half a unit short: the climb
	#never gets to where it's left)
	for top in tops:
		ends = sorted(top, key=side)
		if all(abs(e[0] - c[0]) + abs(e[2] - c[2]) < 0.15 for e, c in zip(ends, (order[2], order[1]))) and 0 < top[0][1] - high <= 1.0:
			order[1], order[2] = (order[1][0], top[0][1], order[1][2]), (order[2][0], top[0][1], order[2][2])
	b[at + 1] = 0x0D
	struct.pack_into('>3f', b, at + 4, *along)
	for k, (p, uv) in enumerate(zip(order, [(0, 0), (0x3F, 0), (0x3F, 0x3F), (0, 0x3F)])):
		struct.pack_into('>3f2H', b, at + 16 * (k + 1), *p, *uv)


def ladders(b):
	#the entities (the refpointer list 0x48, 16 bytes a row, and the entity list 0x50, 20) whose variant 6
	#(+0x40: a bit a variant, the rest the offset to a word each) has edges and polygons: their flags
	seen, changed = set(), 0
	for head, size in ((0x48, 16), (0x50, 20)):
		at = rel(b, head + 4)
		for i in range(max(struct.unpack_from('>h', b, head)[0], 0) if at else 0):
			entity = be32(b, at + i * size + 8)
			if not entity or entity in seen or entity + 0x44 > len(b) or be32(b, entity) & 0xFFF0 != 0x600: continue
			seen.add(entity)
			word = be32(b, entity + 0x40)
			if not word & 1 << 6: continue
			entry = entity + 0x40 + (word >> 8) + 4 * bin(word & 0x3F).count('1')
			header = entry + (be32(b, entry) >> 8)
			tops = []
			for lists, rows, old, new in ((header, header + 4, OLD_TOP, TOP), (header + 8, header + 12, OLD_RUNG, RUNG)):
				c = rel(b, rows)
				for _ in range(be32(b, lists) if c else 0):
					n = b[c]
					#edges: a flag short in each of the n records behind the first, polygons: in the first
					for f in ([c + (k + 1) * 16 + 2 for k in range(n)] if old == OLD_TOP else [c + 2]):
						flags = struct.unpack_from('>H', b, f)[0]
						if flags & old:
							struct.pack_into('>H', b, f, flags & ~old | new)
							changed += 1
							if old == OLD_RUNG: rung(b, c, tops)
							else: tops.append((struct.unpack_from('>3f', b, f - 14), struct.unpack_from('>3f', b, f + 2)))
					c += (n + 1) * 16
	return changed


def animscript_events(b, hash):
	#the header's animscript list (0x68: a count, rel): its hash, then its place; commands from +0x44
	#(cmd, size, frame, start, length, ...), an event's data (cmd 11) from +12, its kind first
	count, at = struct.unpack_from('>h', b, 0x68)[0], rel(b, 0x6C)
	for i in range(count):
		e = at + 16 * i
		if be32(b, e) != hash: continue
		script = be32(b, e + 8) if be32(b, be32(b, e + 8)) == 0x300 else e + 8 + be32(b, e + 8)
		out, c = [], script + 0x44
		while b[c + 1]:
			if b[c] == 11: out.append((struct.unpack_from('>h', b, c + 4)[0], [be32(b, c + 12 + 4 * k) for k in range((b[c + 1] - 12) // 4)]))
			c += b[c + 1]
		return [words for start, words in sorted(out, key=lambda e: e[0])]
	return None


def grim(commands):
	#an OnCreate script of these commands (12 bytes each), an end behind them
	head = bytes(4) + b'\xff\0' + b'\xff' * 30 + struct.pack('>H', len(commands) + 1) + b'GRIM:)\0\x18\x18\x01\x38\0\0\0'
	handler = bytes(4) + b'OnCreate\0\0' + bytes(4) + b'\xff\xff'
	return head + handler + b''.join(commands) + bytes([0x17]) + bytes(11)


def grow(b, at, more):
	#more bytes behind the file (from at, the old end): its sizes in the header and the end of the
	#section it ends with (the section list's entry and the section's own first word), as eurochef does
	old = len(b)
	if be32(b, 0x14) != old or be32(b, 0x18) != old: raise SystemExit('the file has parts loaded on their own')
	b[old:] = bytes(at - old) + more
	b += bytes(-len(b) % 32)
	put(b, 0x14, len(b))
	put(b, 0x18, len(b))
	if be32(b, 0x20) == old: put(b, 0x20, len(b))
	put(b, 0x24, be32(b, 0x24) + len(b) - old)
	sections = rel(b, 0x44)
	for i in range(struct.unpack_from('>h', b, 0x40)[0]):
		if be32(b, sections + 16 * i + 8) != old: continue
		put(b, sections + 16 * i + 8, len(b))
		if be32(b, be32(b, sections + 16 * i + 4)) == old: put(b, be32(b, sections + 16 * i + 4), len(b))


def quiet_cutscenes(b, other=lambda hash: None):
	#every type 2 trigger a relay (the header's comment): its values taken out in bit order, changed, put back
	triggers = trigger_header(b)
	types = rel(b, triggers + 12)
	done, scripts = [], []
	table = rel(b, triggers + 8)
	known = 0 #the file's scripts: the table's entries that point at one
	while table and rel(b, table + 8 * known) and b[rel(b, table + 8 * known) + 0x26:rel(b, table + 8 * known) + 0x2A] == b'GRIM': known += 1
	for index in range(be32(b, triggers)):
		at = trigger_record(b, index)
		kind = be32(b, types + 16 * struct.unpack_from('>H', b, at)[0])
		if kind not in (CUTSCENE, PHONE): continue
		flags = be32(b, at + 8)
		values = {bit: be32(b, at + 0x30 + 4 * k) for k, bit in enumerate(i for i in range(32) if flags >> i & 1)}
		if 24 not in values: raise SystemExit(f'cutscene {index}: no animscript')
		#the animscript is the file's, or in the file e1 names (a cutscene's 0105, a level's other part)
		hash, file = values.pop(24), values.pop(25, None)
		if kind == PHONE:
			#the call's lines are left out: what it sends when it's over (d15) goes at once
			events = [[SEND, 0, values.get(15, NONE), LINK + link] for link in sorted(bit - 16 for bit in values if 16 <= bit < 23)]
			if values.get(15, NONE) == NONE: events = []
			struct.pack_into('>H', b, at, next(k for k in range(0x400) if be32(b, types + 16 * k) == CUTSCENE))
		else: events = animscript_events(b, hash)
		if events is None and file is not None and other(file) is not None: events = animscript_events(other(file), hash)
		if events is None: raise SystemExit(f'cutscene {index}: no animscript {hash:08X} (file {file or 0:08X})')
		links = {bit - 16 for bit in values if 16 <= bit < 23}
		commands, sends, flagged = [], [], False
		for words in events:
			if words[0] in (SEND, START):
				message, link = (words[2], words[3]) if words[0] == SEND else (NONE, words[2])
				if link - LINK in links:
					sends.append((message, link - LINK))
					commands.append(struct.pack('>4BII', 0x43, 0, 0, 0xF, message, link - LINK + 1))
			elif words[0] == FLAG:
				value = struct.unpack('>f', struct.pack('>I', words[3]))[0]
				commands.append(struct.pack('>4BIi', 0x35, 0, 0, 0xF, words[2], round(value)))
				flagged = True
		values[1] = values.get(1, 0) | QUIET
		game = be32(b, at + 4) & ~2
		if sends and not flagged and len({m for m, _ in sends}) == 1 and sends[0][0] != NONE and sorted(l for _, l in sends) == sorted(links):
			values[15], game = sends[0][0], game | 2
		elif commands:
			#a script is deleted with its trigger going off (fn_80023E60) before it ran: this one stays on
			values[1] &= ~(QUIET & ~ALIVE)
			values[26] = known + len(scripts)
			scripts.append(grim(commands))
		#short of room: d3 when it's no flag (fn_8003C030 takes only a 0x4200xxxx with a low half)
		if len(values) > bin(flags).count('1') and values.get(3) == 0x42000000: del values[3]
		if len(values) > bin(flags).count('1'): raise SystemExit(f'cutscene {index}: no room')
		words = [values[bit] for bit in sorted(values)]
		b[at + 0x30:at + 0x30 + 4 * bin(flags).count('1')] = struct.pack(f'>{len(words)}I', *words) + bytes(4 * (bin(flags).count('1') - len(words)))
		put(b, at + 8, sum(1 << bit for bit in values))
		put(b, at + 4, game)
		done.append(index if 26 not in values else f'{index} (script {values[26]})')
	if scripts:
		#a new table behind the file: the old entries (rel to themselves, a word each) and the new scripts
		start = len(b) + (-len(b) % 32)
		entries = known + len(scripts)
		place, more = start + 8 * entries, b''
		for script in scripts:
			more += script + bytes(-len(script) % 16)
		table_bytes = b''
		for i in range(known):
			table_bytes += struct.pack('>iI', rel(b, table + 8 * i) - (start + 8 * i), be32(b, table + 8 * i + 4))
		for i, script in enumerate(scripts):
			table_bytes += struct.pack('>iI', place - (start + 8 * (known + i)), 0)
			place += len(script) + (-len(script) % 16)
		grow(b, start, table_bytes + more)
		put(b, triggers + 8, start - (triggers + 8))
	return done


def no_poses(b):
	#a start with a pose (d6 0x09000000 + its animation) leaves the player stuck in it: the game's
	#own starts all have 0x09000000
	triggers = trigger_header(b)
	types, done = rel(b, triggers + 12), []
	for index in range(be32(b, triggers)):
		at = trigger_record(b, index)
		flags = be32(b, at + 8)
		if be32(b, types + 16 * struct.unpack_from('>H', b, at)[0]) != SPAWN or not flags >> 6 & 1: continue
		d6 = at + 0x30 + 4 * bin(flags & 0x3F).count('1')
		if be32(b, d6) >> 24 == 9 and be32(b, d6) != 0x09000000:
			put(b, d6, 0x09000000)
			done.append(index)
	return done


def entrance_posed(b, index):
	#a start with a pose and no d0: the pose's place is d0 1's (the values go in bit order, d0 first)
	at = trigger_record(b, index)
	flags = be32(b, at + 8)
	if flags & 1 or not flags >> 6 & 1: raise SystemExit(f'trigger {index}: flags {flags:08X}')
	d6 = at + 0x30 + 4 * bin(flags & 0x3F).count('1')
	if be32(b, d6) >> 24 != 9: raise SystemExit(f'trigger {index}: d6 {be32(b, d6):08X}')
	b[at + 0x34:d6 + 4] = b[at + 0x30:d6]
	put(b, at + 0x30, 1)
	put(b, at + 8, (flags & ~0x40) | 1)
	return at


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
	files_by_hash = {}
	def other(hash):
		#a file of the old build by its hash (an animscript a cutscene names in it)
		if not files_by_hash:
			for path in src.glob('*.edb'):
				with open(path, 'rb') as f: head = f.read(8)
				if head[:4] == GEOM: files_by_hash.setdefault(be32(head, 4), path)
		return files_by_hash[hash].read_bytes() if hash in files_by_hash else None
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
			if source.startswith(('mt_', 'm_')): #names itself: the level (not in its textures' pixels)
				for at in places(b, old):
					if at < textures(b): put(b, at, level); changes.append(f'{source} +{at:X} itself')
			if name in ITSELF:
				found = loads(b, ITSELF[name])
				if len(found) != 1: raise SystemExit(f'{source}: {len(found)} loads of {ITSELF[name]:08X}')
				put(b, found[0], level); changes.append(f'{source} +{found[0]:X} loads itself')
			if source in ENTRANCE_POSED:
				changes.append(f'{source} trigger {ENTRANCE_POSED[source]} at +{entrance_posed(b, ENTRANCE_POSED[source]):X} entrance 1')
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
			climbs = ladders(b)
			if climbs: changes.append(f'{source} {climbs} ladder flag(s)')
			if out.startswith('mt_'):
				quiet = quiet_cutscenes(b, other)
				if quiet: changes.append(f'{source} cutscene(s) {", ".join(map(str, quiet))} relays')
				posed = no_poses(b)
				if posed: changes.append(f'{source} start(s) {", ".join(map(str, posed))} without a pose')
			path = dst / (out.format(PREFIX + name) + '.edb')
			path.write_bytes(b)
			print(f'{path.name} ({WRAPPER if source == "WRAPPER" else source}): {old:08X} -> {new:08X}')
		print(f'  {len(changes)} reference(s): ' + ', '.join(changes))
	for name, low in MAPS:
		geometry = bytearray((src / f'mpg_{name}.edb').read_bytes())
		gold, gnew = be32(geometry, 4), KIND['mg'] | low
		put(geometry, 4, gnew)
		out = dst / f'mg_{PREFIX}mp_{name}.edb'
		climbs = ladders(geometry)
		out.write_bytes(geometry)
		print(f'{out.name} (mpg_{name}): {gold:08X} -> {gnew:08X}' + (f', {climbs} ladder flag(s)' if climbs else ''))
		for ending, folder, add in MODES:
			b = bytearray((src / f'mpt_{name}_{ending}.edb').read_bytes())
			old, new = be32(b, 4), KIND['mt'] | (low + add)
			for at in places(b, old): put(b, at, new)
			found = loads(b, gold)
			if len(found) != 1: raise SystemExit(f'mpt_{name}_{ending}: {len(found)} loads of its mpg_')
			put(b, found[0], gnew)
			(dst / folder).mkdir(exist_ok=True)
			out = dst / folder / f'mt_{PREFIX}mp_{name}.edb'
			climbs = ladders(b)
			out.write_bytes(b)
			print(f'  {folder}/{out.name} (mpt_{name}_{ending}): {old:08X} -> {new:08X}, +{found[0]:X} loads mg_' + (f', {climbs} ladder flag(s)' if climbs else ''))
	return 0


if __name__ == '__main__':
	sys.exit(main())
