# Wii Remote: how it was got working on Windows

A real Wii Remote with its Nunchuk plays the game the way it does on a Wii: the pointer aims, the Nunchuk's stick moves, shaking and rumble work. There's no launch option: the game looks for paired Remotes by itself, also while it runs. The first Remote is player 1, in place of the keyboard and the gamepad; a second one is player 2, and so on.

The code is `wiikit/runtime/wiimote.cpp` (reads the Remote through SDL's HID API) and `wiikit/runtime/wpad.cpp` (hands it to the game's own KPAD, Nintendo's Remote library, see section 4), carried in `patches/wiikit.patch`. On the game's side, `port/input/` leaves the sprint to the game's own Remote layout (A) while a Remote is played.

## 1. Build and install

In the dev container:
```bash
make win FONTS=dolphin-sys/GC DSY=dolphin-sys/totaldb.dsy
```
In the Ubuntu shell (the container can't see `C:`):
```bash
cd /mnt/c/temp && unzip -o ~/Janus-Project/build/Janus-Project-win64.zip   # keeps game\
```

## 2. Pair the Remote (the part that took work)

Pairing through Settings > Bluetooth & devices > Add device doesn't work on Windows 11: the dialog asks for a PIN and won't take an empty one. (The PIN the Remote really wants is the PC's Bluetooth address as raw bytes, which can't be typed.) A Remote that shows up there as **"Not connected"** is paired but asleep, and the game can't see it.

**In the game (easiest):** F1 > Control Settings > Wii Remote Settings > **Pair Wii Remote**, select it, then press the **red sync button** under the Remote's battery cover. It searches for about 30 seconds, forgets a stale pairing of the Remote by itself, and pairs it with the right PIN, the way Dolphin does it (`wiikit/runtime/wiipair.cpp`). The row shows how it's going, and `run.log` has the details on lines starting with `wiipair:`. If it says "Connected ... (not paired)", the Remote works until it switches off; pair it again later for a lasting pairing.

Without the game, first remove the Remote from Bluetooth & devices if it's listed. Then use one of these:

**A. Windows's old pairing wizard** (it doesn't list a Remote Windows still remembers)
1. Win+R, `DevicePairingWizard`, Enter.
2. Press the **red sync button** under the Remote's battery cover.
3. Pick "Nintendo RVL-CNT-01", Next.
4. At the code, leave it empty and click Next (or pick "Pair without using a code").
5. Wait for the drivers to install, with the Remote's LEDs still blinking.

**B. Let Dolphin pair it** (it sends the right PIN)
1. Dolphin > Controllers > Wii Remote 1: **Real Wii Remote** (Bluetooth passthrough off).
2. **Pair Up** (or Refresh), then the **red sync button** on the Remote.
3. Once Dolphin has it, **close Dolphin completely**: only one program can have the Remote.

Paired with the red sync button and the right PIN, the Remote remembers the PC, and a button press on it later should reconnect it.

## 3. Play

1. A powered sensor bar in front of the screen: a Wii's (with the Wii on), or a USB or battery one.
2. `C:\temp\Janus-Project-win64\Janus-Project.exe`.
3. One LED on the Remote stays lit: it's player 1. Plug in the Nunchuk to move.

`run.log` in the install folder says what was found, on lines starting with `wiimote:`.

Rumble is off until it's turned on in F1 > Control Settings > Wii Remote Settings > **Wii Remote Rumble** (kept in `settings.env` as `LAUNCH_REMOTERUMBLE`; `GE_REMOTE_RUMBLE=1` turns it on for one start). A gamepad's rumble isn't affected.

F1 > Control Settings > Wii Remote Settings > **Sensor Bar Position** says how far above or below the screen's middle the sensor bar is, so that pointing at the middle of the screen puts the cursor there. It starts at 12.5% Above, a Wii's setting for a bar on top of the TV (12.5% Below is its bar under the TV). Point at the middle and slide it until the cursor sits there. It's kept in `settings.env` as `LAUNCH_SENSORBAR`, in percent of the screen's height (less than 0 above).

F1 > Control Settings > Wii Remote Settings > **Shake to Recenter**: on (the game's own way), shaking the Remote pulls the cursor to the middle of the screen for a second. Off, the cursor stays where you point; what the shake does in the game (a melee, a reload, by the layout) stays the same. It's kept in `settings.env` as `LAUNCH_SHAKERECENTER`.

The game has its own Remote settings, on its Advanced Wii Remote Settings page, kept in its save, so Dolphin and this port each have their own:
- **Turn While Cursor Offscreen**: on, the view keeps turning while the cursor is past the screen's edge. Off, the game shows a red "no" sign instead and brings the aim back.
- **Auto Recenter**: the aim drifting back to the middle.
- **Camera Styles**: **Turn Style** (turning by pointing at the edges, or otherwise) and **Look** (looking up and down the same way).
- **Cursor Settings** and **ADS Cursor Settings**: how fast the cursor moves, in play and aiming down the sight.

## 4. How the Remote reaches the game

On a Wii, two Nintendo libraries sit between the Remote and the game. **WPAD** unpacks the Remote's raw reports (the IR camera's dots, the accelerometer counts, the Nunchuk's stick and buttons), and **KPAD** turns them into what the game reads: the pointer, the tilt, the distance, the stick, smoothing, and whether the Remote points at the screen at all. Dolphin, set to "Real Wii Remote", only passes the raw reports to the game, and the game's own KPAD does the rest. That's why a Remote feels the same there as on a Wii.

### Where it started: wiikit's own KPAD

At first, wiikit replaced KPAD: `wiimote.cpp` worked out the pointer and the rest itself, and `wpad.cpp`'s `KPADRead` wrote the finished values into the game. The game's own KPAD never ran. Everything KPAD does had to be copied by hand (picking the sensor bar's two ends among the dots, turning the pointer back by the Remote's tilt, the pointer's range and smoothing, the stick's clamp, the aiming offset, keeping the pointer on the screen), and every difference from a Wii showed up as a problem in play: sprint that came and went, a mirrored lean, a pointer that climbed when tilted, a jerky pointer near the bar, turns that stopped at the screen's edge, a shaking cursor, the game's "not pointing" sign. Each was fixed in turn, but the next difference was always still to be found.

### Now: the game's own KPAD, as in Dolphin

A real Remote now goes through the game's own KPAD, the way Dolphin does it:

1. `wiimote.cpp` only unpacks each report the way WPAD does: the camera's dots (y turned over, as WPAD does), the accelerometers in counts from 0 g, the stick from its centre, the buttons. It queues them.
2. The game's `KPADInitEx` runs as compiled, and registers its connect and sampling callbacks with WPAD.
3. When the game calls `KPADRead` for a channel with a real Remote, `wpad.cpp` hands each queued report to KPAD's sampling callback (through `WPADRead`), then runs the game's own `KPADRead`. With no new report since the last read (the game can run at 120 frames a second, a PC's Bluetooth gives the Remote's 100 reports), the last one is handed over again.
4. The WPAD functions KPAD calls are answered by wiikit's stand-ins. MotionPlus is answered as not attached.
5. The camera's dots are corrected as WPAD corrects them. Each Remote carries its own calibration (its EEPROM from 0x00, read as it connects), and the game's own WPAD code (`WPADiParseCalibration`) works out from it an offset and a small turn, which every dot gets before KPAD sees it. `run.log` says what it found, for example `wpad: channel 1: the camera's calibration (the Remote's): offset -32.1, -3.0, centre 511.9, 383.5, turn 0.0075` (an offset that size moves the cursor about 4% of the screen sideways).

So the pointer, the sticks, the tilt and the "not pointing" sign are KPAD's own, as on a Wii. Keyboard, mouse, gamepad and Classic Controller still go through wiikit's `KPADRead`, as before.

The one thing wiikit still sets inside KPAD is the Sensor Bar Position: a Wii only has Above and Below (0.2 of the camera's width, 12.5% of the screen), and the slider's amount is written into KPAD's centre and scale before each read, worked out as KPAD does it.

### Trying the earlier path

The earlier path is still there, for comparison or if a Remote misbehaves with the game's KPAD. Start the game from a `cmd` window:
```
cd /d C:\temp\Janus-Project-win64
set WIIKIT_KPAD=hle
Janus-Project.exe
```
`run.log` then says `wpad: WIIKIT_KPAD=hle: a real Remote through wiikit's own KPADRead`. Without it, `run.log` says `wpad: channel 1: a real Remote through the game's KPAD` once a Remote is played. The `WIIKIT_REMOTE_FLIP_X`, `WIIKIT_REMOTE_FLIP_Y` and `WIIKIT_REMOTE_GAIN` settings below only work on the earlier path.

## Troubleshooting

| `run.log` says | Meaning |
|---|---|
| `Nintendo's HID devices: none` | Windows has no Remote connected right now (it's "Not connected" there). Pair it again (F1 > Control Settings > Wii Remote Settings > Pair Wii Remote). |
| `a Wii Remote that can't be opened` | Another program has it, often Dolphin. Close it. |
| `report XX couldn't be sent`, `stopped answering while it was set up` | The Remote doesn't take the way commands are sent. Some Remotes need Windows's other send method (Dolphin falls back to it); not done in the code yet. |
| `the IR camera didn't take its setup`, or no pointer | No IR: check the sensor bar is powered and in front of the Remote. |

Settings as environment variables (`set NAME=value` in a `cmd` window, then `Janus-Project.exe` from that window):
- `WIIKIT_REMOTE_LOG=1`: logs every report that isn't a data report, and the sensor-bar dots the camera sees whenever their number changes.
- `WIIKIT_REMOTES=0`: Remotes are left alone.
- `WIIKIT_KPAD=hle`: the earlier path, wiikit's own KPAD (section 4). With it only:
  - `WIIKIT_REMOTE_FLIP_X=0`: the pointer goes left when you point right (left and right are flipped by default, which is what worked here).
  - `WIIKIT_REMOTE_FLIP_Y=1`: the pointer goes up when you point down.
  - `WIIKIT_REMOTE_GAIN=1.5` (or `0.8`): the pointer is too slow (or too fast).

If no pairing works with the PC's Bluetooth adapter, a Mayflash DolphinBar in mode 4 avoids Windows's pairing altogether (and is a sensor bar).

## Linux

Pair it in the desktop's Bluetooth settings, then make its hidraw device yours, once:
```bash
sudo cp port/package/linux/52-wiimote.rules /etc/udev/rules.d/ && sudo udevadm control --reload
```
and switch the Remote off and on.
