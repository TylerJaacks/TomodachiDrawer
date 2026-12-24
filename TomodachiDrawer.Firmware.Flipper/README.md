# Tomodachi Drawer for Flipper Zero

This external Flipper Zero application plays TDLD controller macros using a
Pokken Tournament Pro Pad-compatible USB HID identity.

## Build

```sh
python3 -m pip install --upgrade ufbt
cd TomodachiDrawer.Firmware.Flipper
ufbt
```

`ufbt` builds against the SDK it has downloaded, and the Flipper refuses an app
built for a different firmware API. If the app does not start, run `ufbt update`
(or update the Flipper firmware) so both match, then build again.

Install the generated FAP from `dist/` with qFlipper or copy it to
`/ext/apps/Games/`. With the Flipper connected to the PC, `ufbt launch` builds,
installs and starts it in one step.

## Transfer a drawing

1. Export a `.tdld` file from TomodachiDrawer with **File -> Export to .tdld**.
2. Copy the file to `/ext/apps_data/tomodachi_drawer/` on the Flipper SD card.
3. On the Switch, open the drawing canvas exactly as you would for the other
   TomodachiDrawer boards.
4. Launch **Tomodachi Drawer** from the Games menu and select the TDLD file.
5. Connect the Flipper Zero to the Switch dock (or to the console with a USB-C
   adapter). Playback starts about three seconds after the Switch detects it.
6. Press **Back** to stop. When the drawing is finished the app shows **Done!**
   and keeps the controller connected until you press **Back**.

While the app is open the Flipper is a controller only, so qFlipper and the CLI
cannot reach it. The normal USB mode comes back when the app exits.

## Layout

- `tomodachi_drawer.c` - the app, its screen and the USB gamepad.
- `tdld_player.c` - the TDLD interpreter. It has no Flipper dependencies and
  must behave like `TomodachiDrawer.Firmware/TomodachiDrawer.Firmware.c`.
