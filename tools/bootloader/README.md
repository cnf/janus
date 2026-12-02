# Pinned Janus bootloader (IDF v5.5.2)

Builds `../../bootloader_components` with IDF v5.5.2, the oldest IDF among the guests (OrcSDR).
Every board uses this same pinned version: a bootloader boots apps of its own or a newer IDF.

One build dir, like the launcher: clean when switching boards.

    cd tools/bootloader
    rm -rf build sdkconfig

    # Tab5
    IDF_VERSION=v5.5.2 idf.py set-target esp32p4 bootloader
    esptool.py --chip esp32p4 -p /dev/ttyACM0 write-flash 0x2000 build/bootloader/bootloader.bin

    # Core2
    IDF_VERSION=v5.5.2 idf.py set-target esp32 bootloader
    esptool.py --chip esp32 -p <port> write-flash 0x1000 build/bootloader/bootloader.bin

Chip settings: `sdkconfig.defaults` (shared) + `sdkconfig.defaults.<target>`.
The boot log then starts with `ESP-IDF v5.5.2 2nd stage bootloader`.

The launcher build (repo root) still builds its own bootloader from the same source with the
launcher's IDF, and `idf.py flash` there writes it. After that, flash this one again, or flash the
launcher with `idf.py app-flash`.
