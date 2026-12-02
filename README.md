<p align="center"><img src="docs/logo.svg" width="128" alt="Janus logo"></p>

# Janus

A firmware launcher for ESP32 boards. Janus lives in the `factory` partition and shows a touch menu of
the firmware images installed in the other app slots. Tap one and it boots. Press RESET and you are
back in the menu.

The guests are ordinary ESP-IDF apps and need **no changes**: no "return to launcher" call, no special
library. That includes third-party firmware you don't build yourself.

![Boot menu](docs/img/menu.png)

## Supported boards

| Board | Chip | Display | Input |
|---|---|---|---|
| M5Stack Tab5 | ESP32-P4 | 1280x720 | touch |
| M5Stack Core2 | ESP32 | 320x240, compact layout | touch, plus the three touch buttons under the screen |

Both have 16 MB flash and two 6 MB guest slots. The board-specific part is kept behind a
`boards/<BOARD>` folder so other boards can be added.

On the Core2 the menu shows one slot per page: swipe, or use the buttons (A previous, B open,
C next).

## Building and flashing

Needs ESP-IDF v6.1 for the launcher and v5.5.2 for the bootloader. The repo has a
[devenv](https://devenv.sh) setup that provides both. Every board uses one `build/` folder; run
`rm -rf build sdkconfig` when switching boards.

| | Tab5 | Core2 |
|---|---|---|
| Preset | `Tab5` | `Core2` |
| Chip (esptool / `set-target`) | `esp32p4` | `esp32` |
| Bootloader offset | 0x2000 | 0x1000 |

1. Build and flash the launcher, partition table and a bootloader:

       idf.py --preset Tab5 build flash monitor      # or --preset Core2

2. Replace that bootloader with one built with ESP-IDF v5.5.2. A bootloader can only boot apps built
   with the same or a newer ESP-IDF, so it has to be built with the oldest IDF among your guests.
   Every board uses the same pinned version:

       cd tools/bootloader
       rm -rf build sdkconfig
       IDF_VERSION=v5.5.2 idf.py set-target esp32p4 bootloader
       esptool.py --chip esp32p4 -p /dev/ttyACM0 write-flash 0x2000 build/bootloader/bootloader.bin

   For the Core2: `set-target esp32`, `--chip esp32`, and offset `0x1000`.

   A later `idf.py flash` in the repo root writes the v6.1 bootloader again. Use `idf.py app-flash`
   for launcher-only updates, or repeat this step. See [`tools/bootloader/README.md`](tools/bootloader/README.md).

3. Install guests, either with **Install from SD** or over USB, app-only, at the slot's offset (the
   same on both boards):

       esptool.py --chip esp32p4 -p /dev/ttyACM0 write-flash 0x110000 my_app.bin   # Slot 0
       esptool.py --chip esp32p4 -p /dev/ttyACM0 write-flash 0x710000 other.bin    # Slot 1

   Don't run `idf.py flash` from a guest's own project: it overwrites the Janus bootloader and
   partition table.

`tools/test_guest` is a minimal guest (project `JanusTest`) for checking the boot paths: it logs its
slot and reset reason, and can restart or crash on a key press.

## Installing firmware from an SD card

Put app images in a `/janus/` folder on a microSD card, insert it, and tap **Install from SD**. The
card is only read when you tap the button.

| Pick a slot | Pick an image |
|---|---|
| ![Pick a slot](docs/img/pick_slot.png) | ![Pick an image](docs/img/pick_image.png) |
| **Confirm** | **Writing** |
| ![Confirm](docs/img/confirm.png) | ![Writing](docs/img/progress.png) |
| **Done** | **Failed** |
| ![Done](docs/img/done.png) | ![Failed](docs/img/failed.png) |

- Name, version, IDF version, build date and size come from the image itself, not the file name.
- Images that can't go in are shown greyed out with the reason: not an app image, built for another
  chip or chip revision, too big for the slot, or corrupt. An image identical to what's already in the
  slot is marked "already installed".
- **Merged images** (from `esptool merge-bin`, the "flash at 0x0" files many projects ship) are
  accepted. Janus reads the partition table inside the file and installs only the app. The
  bootloader, partition table and data partitions in the file are ignored.
- Every check runs before anything is erased. After writing, the slot is read back and its SHA-256
  checked. The image header is written last, so an interrupted install leaves an empty slot, never a
  half-written app the bootloader would try to run.
- Janus only ever writes app slots. It never touches the bootloader, the partition table, the
  launcher, NVS or data partitions.

After an install, press RESET; the new app appears in the menu.

## How it works

Switching between apps on an ESP32 always means a reset: only the second-stage bootloader can pick
which app image runs. So Janus replaces that bootloader with a small custom one
([`bootloader_components/main/bootloader_start.c`](bootloader_components/main/bootloader_start.c))
that decides from **why the chip reset**:

| Reset | Boots |
|---|---|
| The app restarted itself (`esp_restart()`, a panic reboot, an RTC watchdog restart) or woke from deep sleep | the app you picked last |
| Anything else: RESET button, power off/on, battery pull, watchdog, flashing over USB | the Janus menu |

The app you picked is stored in a 4 KB `janus_boot` partition that only the launcher writes. The
bootloader only reads it, and never writes flash. If the stored app is missing or fails verification,
it boots the menu.

What this means in practice:

- A guest that reboots itself (updates, settings changes, crash recovery) stays in that guest.
- The RESET button always gets you back to the menu, even from a guest that crash-loops.
- Janus does not use `otadata`, so a guest that marks itself valid with the usual OTA rollback calls
  can't take over the boot.

On the Tab5 every physical reset, even a battery pull, reports the same reset code as a hardware
watchdog. So a guest that hangs and gets reset by the watchdog lands in the menu, not back in itself.

To start a guest, the launcher stores the pick and restarts. On the Core2 (ESP32) it uses a full
digital-system reset instead of `esp_restart()`, so the guest starts with the chip as clean as after
power-on. With a plain CPU restart, CircuitPython couldn't draw on the display after the launcher.

## The shared partition table

Every guest boots under Janus's partition table instead of its own, so that table has to hold every
partition any guest looks up. Both boards use the same app layout (launcher in `factory`, two 6 MB
slots at the same offsets). They differ in the data partitions their guests need.

The Tab5 table ([`boards/tab5/partitions.csv`](boards/tab5/partitions.csv)):

| Partition | Offset | Size | Used for |
|---|---|---|---|
| `nvs` | 0x9000 | 24 KB | shared by the launcher and all guests |
| `phy_init` | 0xf000 | 4 KB | |
| `factory` | 0x10000 | 1 MB | Janus |
| `ota_0` (Slot 0) | 0x110000 | 6 MB | guest |
| `ota_1` (Slot 1) | 0x710000 | 6 MB | guest |
| `coredump` | 0xd10000 | 256 KB | OrcSDR |
| `orcmaps_world` | 0xd50000 | 1 MB | OrcSDR map data |
| `janus_boot` | 0xe50000 | 4 KB | the boot selection |

The Core2 table ([`boards/core2/partitions.csv`](boards/core2/partitions.csv)) has the same first
five entries, then:

| Partition | Offset | Size | Used for |
|---|---|---|---|
| `coredump` | 0xd10000 | 64 KB | |
| `janus_boot` | 0xd20000 | 4 KB | the boot selection |
| `user_fs` | 0xd30000 | 2880 KB | FAT; CircuitPython's `CIRCUITPY` drive |

A guest does not need rebuilding for this table. ESP-IDF apps read the partition table from flash at
runtime and aren't tied to a flash address. What a guest needs:

- its app fits in a 6 MB slot;
- every partition it looks up (by label or subtype) exists in this table;
- it was built with an ESP-IDF at least as new as the bootloader (v5.5.2).

A guest that boots but finds a partition missing often just reboots, so it looks like a boot loop.
CircuitPython did this on the Core2 until `user_fs` was added.

## Project layout

| Path | What |
|---|---|
| `main/` | the launcher app: boot menu, Install from SD flow (`ui.c`, `janus.c`) |
| `components/launcher_core/` | board-independent: slot scan, boot selection, SD image checks and install |
| `components/janus_policy/` | the `janus_boot` record shared by the launcher and the bootloader |
| `bootloader_components/` | the custom second-stage bootloader |
| `boards/tab5/` | Tab5 display, touch, SD card, partition table, sdkconfig |
| `boards/core2/` | Core2 display, touch + buttons, SD card, partition table, sdkconfig |
| `tools/bootloader/` | builds the bootloader with ESP-IDF v5.5.2, for every board |
| `tools/test_guest/` | minimal guest app for testing |
| `docs/mockups/` | HTML mockups of every screen |
| `docs/logo.svg` | the logo |

## Known limitations

- No way back from a guest except RESET (or power off/on). Janus can't add a menu entry or gesture
  inside a guest without changing it.
- Slots have a fixed size. Changing the partition layout means re-installing the guests.
- All guests share one NVS partition. Two guests that use the same NVS namespace and keys will see
  each other's settings.
- The Core2 build is for the original Core2 (AXP192 power chip). The Core2 v1.1 (AXP2101) needs
  `CONFIG_BSP_PMU_AXP2101=y` in `boards/core2/sdkconfig.defaults`; untested.
- Not built yet: deleting images from the card, installing data partitions (such as map files), and
  updating Janus itself from the SD card.

## Thanks

The bootloader is based on ESP-IDF's stock `bootloader_start.c` and its
`examples/custom_bootloader/bootloader_multiboot` example.

## License

MIT, see [LICENSE](LICENSE).
