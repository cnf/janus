#pragma once

// Boot selection record: the contract between the Janus launcher (writer) and the Janus
// bootloader (reader). Header-only, stdint only, so the bootloader can include it.
//
// Lives at the start of the data partition with subtype JANUS_POLICY_SUBTYPE (label janus_boot).
// Erased flash (all 0xFF) or a bad magic/CRC means "no selection": the launcher boots.
//
// Bootloader rule: on a guest software reset (esp_restart, panic, RTC-WDT restart 0x09) or deep-sleep
// wake the record's slot boots, if it holds a valid image. Every other reset (RESET button, power,
// other watchdogs, USB/JTAG) ignores the record and the launcher boots.

#include <stdint.h>

#define JANUS_POLICY_SUBTYPE 0x4A        // data partition subtype ('J')
#define JANUS_POLICY_MAGIC   0x314E534AU // "JSN1" as little-endian bytes
#define JANUS_POLICY_VERSION 1

typedef struct {
    uint32_t magic;       // JANUS_POLICY_MAGIC
    uint8_t  version;     // JANUS_POLICY_VERSION
    uint8_t  ota_slot;    // guest to boot: ota_<n>
    uint8_t  reserved[2]; // 0xFF
    uint32_t crc;         // esp_rom_crc32_le(0, record, offsetof(crc))
} janus_policy_t;

_Static_assert(sizeof(janus_policy_t) == 12, "janus_policy_t layout is a flash ABI");
