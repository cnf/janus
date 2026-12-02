# Pinned Janus bootloader (IDF v5.5.2)

Builds `../../bootloader_components` with IDF v5.5.2, the oldest IDF among the guests (OrcSDR).

    cd tools/bootloader
    IDF_VERSION=v5.5.2 idf.py bootloader
    esptool.py --chip esp32p4 -p /dev/ttyACM0 write-flash 0x2000 build/bootloader/bootloader.bin

The boot log then starts with `ESP-IDF v5.5.2 2nd stage bootloader`.

The launcher build (repo root) still builds its own bootloader from the same source with the
launcher's IDF, and `idf.py flash` there writes it. After that, flash this one again, or flash the
launcher with `idf.py app-flash`.
