# Wii Remote: how it was got working on Windows

A real Wii Remote with its Nunchuk plays the game the way it does on a Wii: the pointer aims, the Nunchuk's stick moves, shaking and rumble work. There's no launch option: the game looks for paired Remotes by itself, also while it runs. The first Remote is player 1, in place of the keyboard and the gamepad; a second one is player 2, and so on.

The code is `wiikit/runtime/wiimote.cpp` (reads the Remote through SDL's HID API) and `wiikit/runtime/wpad.cpp` (hands it to the game), carried in `patches/wiikit.patch`. On the game's side, `port/input/` leaves the sprint to the game's own Remote layout (A) while a Remote is played.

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

Rumble can be turned off in F1 > Control Settings > Wii Remote Settings > **Wii Remote Rumble** (kept in `settings.env` as `LAUNCH_REMOTERUMBLE`; `GE_REMOTE_RUMBLE=0` does it for one start). A gamepad's rumble isn't affected.

F1 > Control Settings > Wii Remote Settings > **Sensor Bar Position** says how far above or below the screen's middle the sensor bar is, so that pointing at the middle of the screen puts the cursor there. It starts at 12.5% Above, a Wii's setting for a bar on top of the TV (12.5% Below is its bar under the TV). Point at the middle and slide it until the cursor sits there. It's kept in `settings.env` as `LAUNCH_SENSORBAR`, in percent of the screen's height (less than 0 above).

## Troubleshooting

| `run.log` says | Meaning |
|---|---|
| `Nintendo's HID devices: none` | Windows has no Remote connected right now (it's "Not connected" there). Pair it again (F1 > Control Settings > Wii Remote Settings > Pair Wii Remote). |
| `a Wii Remote that can't be opened` | Another program has it, often Dolphin. Close it. |
| `report XX couldn't be sent`, `stopped answering while it was set up` | The Remote doesn't take the way commands are sent. Some Remotes need Windows's other send method (Dolphin falls back to it); not done in the code yet. |
| `the IR camera didn't take its setup`, or no pointer | No IR: check the sensor bar is powered and in front of the Remote. |

Pointer settings, as environment variables (`set NAME=value` in a `cmd` window, then `Janus-Project.exe` from that window):
- `WIIKIT_REMOTE_FLIP_X=0`: the pointer goes left when you point right (left and right are flipped by default, which is what worked here).
- `WIIKIT_REMOTE_FLIP_Y=1`: the pointer goes up when you point down.
- `WIIKIT_REMOTE_GAIN=1.5` (or `0.8`): the pointer is too slow (or too fast).
- `WIIKIT_REMOTE_LOG=1`: logs every report that isn't a data report, and the sensor-bar dots the camera sees whenever their number changes (for a jerky pointer).
- `WIIKIT_REMOTES=0`: Remotes are left alone.

If no pairing works with the PC's Bluetooth adapter, a Mayflash DolphinBar in mode 4 avoids Windows's pairing altogether (and is a sensor bar).

## Linux

Pair it in the desktop's Bluetooth settings, then make its hidraw device yours, once:
```bash
sudo cp port/package/linux/52-wiimote.rules /etc/udev/rules.d/ && sudo udevadm control --reload
```
and switch the Remote off and on.
