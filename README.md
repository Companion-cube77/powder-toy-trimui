# The Powder Toy for muOS (Trimui Smart Pro)

Builds The Powder Toy from the official source on GitHub Actions and packages it as a muOS `.muxapp`,
with a gamepad-to-mouse/keyboard layer (`muos/tptpad.c`) so the whole game is playable without a mouse.
No fork of the game is needed: the shim is injected with LD_PRELOAD and the device's own SDL2 is used.

Written for muOS 2606.0 "Andromeda". Not tested on hardware by the author: expect to iterate (see Troubleshooting).

## Build
1. Create a new GitHub repository (public, so the free arm64 runners are available) and upload everything in this folder.
2. Open **Actions > Build Powder Toy for muOS > Run workflow**. Leave `tpt_ref` as `master`, or enter a release tag.
3. When it finishes, download the **PowderToy-muOS** artifact. Unzip once to get `PowderToy.muxapp`.

## Install
1. Copy `PowderToy.muxapp` to `ARCHIVE/` on the SD card the OS runs from.
2. On the device: **Applications > Archive Manager**, install it, then launch **PowderToy** from Applications.

## Your saves
Copy your `.cps` files into `PowderToy/data/Saves/` inside the app folder (it is created on first launch),
then open them from the in-game local browser (the folder icon). If they don't show up, save one in-game
and check where the file lands; that folder is the right one.
Do not copy your PC `powder.pref`; the launcher writes a fullscreen 1280x720-friendly one.
Not needed: `Powder.exe`, `steam_autocloud.vdf`, `readme.txt`. `license.txt` is already covered by the license files packed in the app.

## Controls
See `CONTROLS.md` (also packed inside the app).

## Troubleshooting
- Black screen or instant exit: read `PowderToy/data/last-run.log`.
- Cursor does not move: set `TPTPAD_DEBUG=1` in `mux_launch.sh`, run again, and check the log. It lists every joystick
  and whether SDL treats it as a game controller. If it says `gamecontroller=0`, muOS's controller mapping was not applied.
- Build fails: open the failing step in the Actions log. Likely causes are a Powder Toy build option that changed
  (edit the `meson setup` line in `.github/workflows/build-muos.yml`) or a missing `-dev` package.
- Picture is small or has black bars: the game renders 612x384 and scales to fit; use the HUD/zoom or change `Scale` in `data/powder.pref`.

## License
The Powder Toy is GPLv3. This packaging and `tptpad.c` are released under the same license.
