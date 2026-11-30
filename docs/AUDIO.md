# Audio packs: the game's music and sounds replaced

An audio pack replaces some of GoldenEye 007's music, ambience, speech or sound effects with files of
your own. The replaced sounds play through the game's own sound engine, exactly where and how the
originals did: at the volume of the game's music or effects slider, with the level's echo, from the
place in the world the sound comes from (a radio on a desk, the club's speakers), quieter behind walls
(with the port's Sound Occlusion and Sound Height), and as loud as the sound they replace.

Packs go in `audiopacks/` next to the game (next to `modpacks/`), a folder or a `.zip` each. F1 >
Enhancements > Audio > Audio Mods turns each one on or off; as many can be on at once as you like.
They work for the game as it is, whichever modpack (or none) is installed. Online they are only yours:
other players hear their own.

## A pack

```
audiopacks/
    My Club Music/
        pack.txt                      optional, see below
        club_2D409B4C.ogg             the club's music
        music/dam 2D401885.mp3        sub-folders are fine
        2DA003E9.wav                  a sound effect
    Another Pack.zip                  a pack in a zip, as it is
```

A file is named for the **hash** of the sound it replaces: eight hex digits anywhere in its name
(`2D409B4C.ogg`, `club_2D409B4C.ogg`, `club music (2D409B4C).ogg`). The formats are `.wav` (8, 16, 24
or 32-bit, or float), `.ogg`, `.mp3` and `.flac`, at any rate, mono or stereo.

Three kinds of hash name what a file replaces:

| hash | what | how it's replaced |
|---|---|---|
| `2D4xxxxx` | **streams**: music, ambience, speech, the cutscenes' sound | any length; looped music loops at your file's loop |
| `2DAxxxxx` | **samples** of the soundbanks: sound effects, short shouts | in the room the original has, see below |
| `2D7xxxxx` | **sounds**: what the game plays by name, a sound picking one of its samples or streams (a gunshot's variations, a guard's lines) | every sample and stream the sound can play gets the file, but those the pack has a file of their own for |

When two packs that are on both have a file for a sound, the first of them by name plays: start the
names with a number (`1 Club`, `2 Everything`) to put them in the order you want.

A quick start: export the sounds you want to replace into a new pack's folder (`python3
tools/audio.py export "audiopacks/My Pack" 2D409B4C`, see below), then replace each file with yours,
keeping its name.

### A modpack's own audio

A level modpack can bring its own music and sounds for its maps: an `audio/` folder in it
(`modpacks/My Maps/audio/`, or in the modpack's zip) is an audio pack like the others, made the same
way and with a `pack.txt` of its own, that plays while that modpack is installed. It's listed in
Audio Mods as "My Maps (modpack)" and can be turned off there; it comes before the packs of
`audiopacks/`. Everyone who has that modpack hears it.

### pack.txt

```
about = Royalty-free music for the club and Dam.
volume = 0.9
2D409B4C volume 0.7
2D401885 loudness off
2D4021C0 silent
```

- `about`: shown in the menu under the pack's name.
- `volume`: every file of the pack this loud (1 is as made, see Loudness).
- `HASH volume V`: one file this loud.
- `HASH loudness off`: one file as loud as it is, not matched to the game's.
- `HASH silent`: silence in that sound's place, as long as it was; no file needed. A pack of only a
  `pack.txt` with `2D409B4C silent` is the game without the club's music, for a stream or a video.

## How a file is made into the game's sound

- **Loudness.** The game's sounds are quiet next to a mastered song: its music sits around -21 dB.
  A file is made as loud as the sound it replaces (the average level of their louder parts), never
  clipping, so a replaced track doesn't jump out. `volume` and `loudness off` change that.
- **Rate and channels.** A file takes the rate and channels of the sound it replaces (resampled, a
  stereo file mixed down for a mono sound). Some music streams have more channels: Dam's and other
  levels' music are four stereo layers (eight channels) the game plays together, the club's three (six
  channels). A stereo file goes into every layer at a share each, so together they're the file once.
  A file with as many channels as the stream fills its layers one by one.
- **Loops.** A looped stream loops at your file's loop, from where the file says: a `.wav`'s loop
  (`smpl` chunk) or an `.ogg`'s `LOOPSTART` and `LOOPLENGTH` (or `LOOPEND`) tags, in samples, as most
  game music rips have them. Without one it loops from the start. A stream that plays once plays
  once. Anything after a loop's end is left out.
- **Length of a sample.** A soundbank's samples are packed into it, so a new one has to fit the room
  the old one had. A longer sound is made at a lower rate until it fits (down to 8000 Hz), then cut.
  Stereo samples (some music stings and menu sounds) stay stereo.
- **TAS mode.** In the deterministic mode a replaced sound keeps the original's length, cut or with
  silence after it, so a line of speech the game waits for ends when it always did.

The first start with a new file makes it (a few seconds for a long song, every file at once);
`audiopacks/.cache` keeps what was made, so the next starts are quick.

A pack turned on or off while the game runs: a stream that is playing changes the next time it
starts, a sample right away (a short hitch while every loaded soundbank is updated).

## Finding a sound's hash

- **F3**, the debug overlay: "streams playing" lists the streams the game is reading, "sounds lately"
  the sounds it asked for in the last three seconds and "samples lately" the samples they played. Play
  to the sound, read the hash: a sound's covers all of its variations.
- **The log**: start the game with `GE_TRACESOUND=1` and every stream and sample is logged as it
  starts (`sound: stream 2D409B4C starts ...`, `sound: sample 2DA003E9 starts ...`), with the frame,
  and every sound the game asks for (`sound: 2D70044D frame ...`).
- **tools/audio.py** (Python 3, in a checkout, with the game in `game/`) lists and exports the game's
  sounds as `.wav` to listen to:

```
python3 tools/audio.py list --loops                  the looped streams (most of the music)
python3 tools/audio.py export out 2D409B4C           one stream as out/2D409B4C.wav
python3 tools/audio.py export out --loops            every looped stream
python3 tools/audio.py samples                       every soundbank's samples, by bank
python3 tools/audio.py samples out --pack COM        and exported, out/BANK/HASH.wav
python3 tools/audio.py sounds 2D7027A6               a sound's samples and streams
python3 tools/audio.py sounds 2DA01125               the sounds that play a sample
```

Streams of `--pack USA` are the English speech, `FRE` and `SPA` the French and Spanish: each language's
lines have hashes of their own, so a pack replaces the speech of the languages it has files for.

## The music of the levels

The streams each mission starts in its first two minutes, its long looped ones (music, or a loop of
ambience: listen to tell). `2D4021C0` and `2D409C9A` play on every mission's loading screen.

| level | streams |
|---|---|
| Nightclub (`mt_zukovskys`) | `2D409B4C` the club's music (6 channels, 4:40, loops from 0:17), `2D409BE8`, `2D409BE9`, `2D409BEA` |
| Dam (`mt_dam`) | `2D401885`, `2D401372`, `2D401C8E`, `2D4016CB` |
| Facility (`mt_facility`) | `2D401CB2`, `2D401048`, `2D401B4C` |
| Airfield (`mt_airfield`) | `2D4015A7`, `2D40478C`, `2D401C8F`, `2D401C90` |
| Dubai (`mt_dubai`) | `2D401B61`, `2D409E39` |
| Severnaya, outside (`mt_severnaya_ext`) | `2D401C64`, `2D401C1C`, `2D4011C9`, `2D401C25` |
| Severnaya, inside (`mt_severnaya_int`) | `2D409B84`, `2D4099ED`, `2D4099EF` |
| Statue Park (`mt_statuepark`) | `2D401CB0`, `2D402169`, `2D4016CB`, `2D401372` |
| Archives (`mt_archives`) | `2D4047A1`, `2D400EC7`, `2D40015E` |
| Tank chase (`mt_tankchase`) | `2D4049F4`, `2D401971`, `2D401562` |
| Railyard (`mt_railyard`) | `2D40478C`, `2D401C8F`, `2D401507`, `2D401C90`, `2D401C8E` |
| Jungle (`mt_jungle`) | `2D4014FA`, `2D401C90`, `2D401C8E`, `2D401010` |
| Solar Park (`mt_solarpark`) | `2D404778`, `2D40205E`, `2D409D45`, `2D402065` |
| Cradle (`mt_corona`) | `2D409BEF`, `2D402019`, `2D4021C7` |


## How it's done

`port/sound/audiopacks.cpp` (the packs, the streams), `samples.cpp` (the soundbanks' samples),
`musx.cpp` (the streams' format), `dsp.cpp` (DSP ADPCM), `soundfile.cpp` and `codecs.cpp` (reading the
files). Their heads have the formats and the game's functions; `docs/CODE.md` has a table. In short:
a stream is a file of its own in `File_COM.000` (or a language's) the game reads 0x20000 bytes at a
time, IMA ADPCM; its length and loop come from a row in a soundbank, not from the stream. A replaced
stream gets a place behind the end of its `.000`, its file-list row points there, and the soundbanks'
rows get the new length and loop. A sample is DSP ADPCM in a soundbank's wave data; it's written over
the original, on the disc for the banks still to load and in memory for the loaded ones.
