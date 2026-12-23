# Tomodachi Drawer for Flipper Zero

This external Flipper Zero application plays TDLD controller macros using a
Pokken Tournament Pro Pad-compatible USB HID identity.

## Build

```sh
python3 -m pip install --upgrade ufbt
cd TomodachiDrawer.Firmware.Flipper
ufbt
```

Install the generated FAP from `dist/` with qFlipper or copy it to
`/ext/apps/Games/`.

## Transfer a drawing

1. Export a `.tdld` file from TomodachiDrawer with **File -> Export to .tdld**.
2. Copy the file to `/ext/apps_data/tomodachi_drawer/` on the Flipper SD card.
3. Launch **Tomodachi Drawer** from the Games menu.
4. Select the TDLD file.
5. Connect the Flipper Zero to the Nintendo Switch.
6. Hold **Back** to stop playback.
