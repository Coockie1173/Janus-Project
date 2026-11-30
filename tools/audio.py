#!/usr/bin/env python3
#the game's sound streams (music, ambience, speech): list them and export them as .wav, to find
#the hash an audio pack replaces (port/sound/audiopacks.cpp)
#    python3 tools/audio.py list [--loops] [--pack COM|USA|FRE|SPA]
#    python3 tools/audio.py export OUT_DIR [HASH ...] [--loops] [--pack ...]
#    python3 tools/audio.py decode FILE.sfx OUT.wav          #a stream file on its own
#
#a stream is a MUSX file (version 10, WII_): its header at 0x40 (DAT8, little endian)
#  +0x04 data size  +0x08 channels  +0x0C rate  +0x10 codec (1 IMA)  +0x14 2 once, 3 looped
#  +0x18 loop start in bytes (-1)  +0x1C loop end in bytes (0)  +0x20 samples  +0x24 loop start in
#  samples (-1)  +0x28 data size  +0x2C loop start in bytes (-1)
#the data from 0x800: blocks of 0x20 a channel in turn, each IMA ADPCM with a 4 byte head (the
#first sample little endian, the step index) and 56 samples, high nibble first (fn_80382410)
import argparse
import os
import struct
import sys
import wave

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
FILES = os.path.join(ROOT, 'game', 'files')
STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
         107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
         876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
         5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
         27086, 29794, 32767]
INDEX = [-1, -1, -1, -1, 2, 4, 6, 8]


def read_list(path):
    b = open(path, 'rb').read()
    be = lambda o: struct.unpack('>I', b[o:o + 4])[0]
    count, names, at, rows = be(8), 0x10 + be(0x10), 0x14, []
    for i in range(count):
        size, h, _, _, places = struct.unpack('>5I', b[at:at + 20])
        at += 20
        place = struct.unpack('>II', b[at:at + 8])[0] if places else 0
        at += 8 * places
        e = names + be(names + i * 4) + i * 4
        name, n = '', 0
        while e + n < len(b):
            ch = (b[e + n] + 0x16 - i - n) & 0xFF
            if not ch:
                break
            name += chr(ch)
            n += 1
        rows.append((h, size, place, name))
    return rows


def head(d):
    if d[:4] != b'MUSX' or d[0x40:0x44] != b'DAT8':
        return None
    w = struct.unpack('<12I', d[0x44:0x74])
    return {'size': w[0], 'channels': w[1], 'rate': w[2], 'codec': w[3], 'loops': w[4] == 3,
            'loop_bytes': w[5], 'samples': w[7], 'loop_samples': w[8]}


def decode(d, h):
    ch = h['channels']
    out = [[] for _ in range(ch)]
    data = d[0x800:0x800 + h['size']]
    for at in range(0, len(data) - 0x1F, 0x20):
        b = data[at:at + 0x20]
        hist = struct.unpack('<h', b[0:2])[0]
        index = b[2] if b[2] <= 88 else 0
        pcm = out[(at // 0x20) % ch]
        for byte in b[4:]:
            for nib in (byte >> 4, byte & 15):
                s = STEPS[index]
                diff = s >> 3
                if nib & 4: diff += s
                if nib & 2: diff += s >> 1
                if nib & 1: diff += s >> 2
                hist = max(-32768, min(32767, hist - diff if nib & 8 else hist + diff))
                index = max(0, min(88, index + INDEX[nib & 7]))
                pcm.append(hist)
    n = min(h['samples'], min(len(p) for p in out))
    return [p[:n] for p in out]


def write_wav(path, chans, rate):
    with wave.open(path, 'wb') as w:
        w.setnchannels(len(chans))
        w.setsampwidth(2)
        w.setframerate(rate)
        frames = bytearray()
        for i in range(len(chans[0])):
            for p in chans:
                frames += struct.pack('<h', p[i])
        w.writeframes(bytes(frames))


def streams(packs):
    for pack in packs:
        path = os.path.join(FILES, 'File_%s.bin' % pack)
        if not os.path.exists(path):
            continue
        data = open(os.path.join(FILES, 'File_%s.000' % pack), 'rb')
        for h, size, place, name in read_list(path):
            if '_str_' not in name:
                continue
            data.seek(place)
            d = data.read(size)
            info = head(d)
            if info:
                yield pack, h, d, info


def main():
    ap = argparse.ArgumentParser(description='the game\'s sound streams')
    ap.add_argument('what', choices=['list', 'export', 'decode'])
    ap.add_argument('rest', nargs='*')
    ap.add_argument('--loops', action='store_true', help='only the looped ones (the music, mostly)')
    ap.add_argument('--pack', action='append', help='COM (music, effects), USA, FRE, SPA (speech)')
    a = ap.parse_args()
    packs = a.pack or ['COM', 'USA']
    if a.what == 'decode':
        d = open(a.rest[0], 'rb').read()
        info = head(d)
        if not info:
            sys.exit('not a stream')
        write_wav(a.rest[1], decode(d, info), info['rate'])
        return
    out = a.rest[0] if a.what == 'export' else None
    wanted = {int(x, 16) for x in a.rest[1:]} if out else set()
    if out:
        os.makedirs(out, exist_ok=True)
    for pack, h, d, info in streams(packs):
        if a.loops and not info['loops']:
            continue
        if wanted and h not in wanted:
            continue
        secs = info['samples'] / info['rate']
        loop = ' loops from %.2f s' % (info['loop_samples'] / info['rate']) if info['loops'] else ''
        print('%08X %s %dch %5d Hz %7.2f s%s' % (h, pack, info['channels'], info['rate'], secs, loop))
        if out:
            write_wav(os.path.join(out, '%08X.wav' % h), decode(d, info), info['rate'])


if __name__ == '__main__':
    main()
