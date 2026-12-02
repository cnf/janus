#include "launcher_install.h"

#include <dirent.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "esp_app_desc.h"
#include "esp_chip_info.h"
#include "esp_flash_partitions.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "psa/crypto.h"
#include "sdkconfig.h"

static const char *TAG = "install";

#define CHUNK            16384
#define HEADER_SECTOR    4096   // written last: no header = empty slot
#define MERGED_TABLE     0x8000 // partition table offset in a merged (flash-from-0) image
#define CHECKSUM_INITIAL 0xEF   // ESP image checksum seed (XOR of all segment data)

typedef struct {
    uint32_t start, len; // segment data, relative to the image start
} range_t;

const char *launcher_img_status_str(launcher_img_status_t s)
{
    switch (s) {
    case LAUNCHER_IMG_OK: return "ok";
    case LAUNCHER_IMG_NOT_APP: return "not an app image";
    case LAUNCHER_IMG_WRONG_CHIP: return "wrong chip";
    case LAUNCHER_IMG_CHIP_REV: return "chip revision not supported";
    case LAUNCHER_IMG_CORRUPT: return "corrupt";
    case LAUNCHER_IMG_READ_ERR: return "read error";
    }
    return "?";
}

static bool read_at(FILE *f, uint32_t off, void *buf, size_t len)
{
    return fseek(f, (long)off, SEEK_SET) == 0 && fread(buf, 1, len, f) == len;
}

// Merged image = flash dump from address 0: the app is the first app partition in the table.
// Checked before "app at 0", because on chips with the bootloader at 0 a merged file starts with
// an image header too (the bootloader's).
static bool find_merged_app(FILE *f, uint32_t fsize, uint32_t *app_off)
{
    if (fsize < MERGED_TABLE + ESP_PARTITION_TABLE_MAX_LEN) {
        return false;
    }
    for (int i = 0; i < ESP_PARTITION_TABLE_MAX_ENTRIES; i++) {
        esp_partition_info_t e;
        if (!read_at(f, MERGED_TABLE + i * sizeof(e), &e, sizeof(e)) || e.magic != ESP_PARTITION_MAGIC) {
            return false; // end of table (MD5 entry / 0xFF) before any app
        }
        if (e.type == PART_TYPE_APP) {
            *app_off = e.pos.offset;
            return true;
        }
    }
    return false;
}

static launcher_img_status_t check_file(FILE *f, uint32_t fsize, launcher_image_t *img)
{
    uint32_t off = 0;
    img->merged = find_merged_app(f, fsize, &off);
    img->offset = off;

    esp_image_header_t h;
    if (off >= fsize || !read_at(f, off, &h, sizeof(h)) || h.magic != ESP_IMAGE_HEADER_MAGIC) {
        return LAUNCHER_IMG_NOT_APP;
    }
    img->chip_id = h.chip_id;
    if (h.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) {
        return LAUNCHER_IMG_WRONG_CHIP;
    }
    esp_chip_info_t chip;
    esp_chip_info(&chip); // revision as major * 100 + minor, same as the header fields
    bool max_set = h.max_chip_rev_full != 0 && h.max_chip_rev_full != 0xFFFF;
    if (chip.revision < h.min_chip_rev_full || (max_set && chip.revision > h.max_chip_rev_full)) {
        return LAUNCHER_IMG_CHIP_REV;
    }
    if (h.segment_count == 0 || h.segment_count > ESP_IMAGE_MAX_SEGMENTS) {
        return LAUNCHER_IMG_CORRUPT;
    }

    uint32_t avail = fsize - off;
    range_t seg[ESP_IMAGE_MAX_SEGMENTS];
    uint32_t pos = sizeof(h);
    for (int i = 0; i < h.segment_count; i++) {
        esp_image_segment_header_t s;
        if (pos + sizeof(s) > avail || !read_at(f, off + pos, &s, sizeof(s))) {
            return LAUNCHER_IMG_CORRUPT;
        }
        pos += sizeof(s);
        if (s.data_len > avail - pos) {
            return LAUNCHER_IMG_CORRUPT;
        }
        seg[i] = (range_t){pos, s.data_len};
        pos += s.data_len;
    }
    uint32_t body = (pos + 1 + 15) & ~15u; // checksum byte ends the 16-byte padding
    uint32_t len = body + (h.hash_appended ? ESP_IMAGE_HASH_LEN : 0);
    if (len > avail) {
        return LAUNCHER_IMG_CORRUPT;
    }
    img->image_len = len;

    // The app description starts the first segment (DROM); bootloader images don't have one.
    esp_app_desc_t d;
    if (seg[0].len < sizeof(d) || !read_at(f, off + seg[0].start, &d, sizeof(d)) ||
        d.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        return LAUNCHER_IMG_NOT_APP;
    }
    snprintf(img->label, sizeof(img->label), "%.*s", (int)sizeof(d.project_name), d.project_name);
    snprintf(img->version, sizeof(img->version), "%.*s", (int)sizeof(d.version), d.version);
    snprintf(img->idf_ver, sizeof(img->idf_ver), "%.*s", (int)sizeof(d.idf_ver), d.idf_ver);
    snprintf(img->date, sizeof(img->date), "%.*s", (int)sizeof(d.date), d.date);
    snprintf(img->time, sizeof(img->time), "%.*s", (int)sizeof(d.time), d.time);

    // One pass over the image: segment checksum, SHA-256 of the body (vs the appended hash),
    // SHA-256 of all image_len bytes (identity, compared with the flash after the write).
    launcher_img_status_t st = LAUNCHER_IMG_CORRUPT;
    uint8_t *buf = malloc(CHUNK);
    psa_hash_operation_t body_op = PSA_HASH_OPERATION_INIT, full_op = PSA_HASH_OPERATION_INIT;
    if (!buf || psa_hash_setup(&body_op, PSA_ALG_SHA_256) != PSA_SUCCESS ||
        psa_hash_setup(&full_op, PSA_ALG_SHA_256) != PSA_SUCCESS || fseek(f, (long)off, SEEK_SET) != 0) {
        st = LAUNCHER_IMG_READ_ERR;
        goto out;
    }
    uint8_t xsum = CHECKSUM_INITIAL, stored_xsum = 0;
    uint8_t stored_hash[ESP_IMAGE_HASH_LEN] = {0};
    for (uint32_t p = 0; p < len;) {
        uint32_t n = len - p < CHUNK ? len - p : CHUNK;
        if (fread(buf, 1, n, f) != n) {
            st = LAUNCHER_IMG_READ_ERR;
            goto out;
        }
        for (int i = 0; i < h.segment_count; i++) {
            uint32_t a = seg[i].start > p ? seg[i].start : p;
            uint32_t b = seg[i].start + seg[i].len < p + n ? seg[i].start + seg[i].len : p + n;
            for (uint32_t k = a; k < b; k++) {
                xsum ^= buf[k - p];
            }
        }
        if (body - 1 >= p && body - 1 < p + n) {
            stored_xsum = buf[body - 1 - p];
        }
        if (p < body) {
            psa_hash_update(&body_op, buf, (body - p < n) ? body - p : n);
        }
        for (uint32_t k = (p > body ? p : body); k < p + n; k++) {
            stored_hash[k - body] = buf[k - p];
        }
        psa_hash_update(&full_op, buf, n);
        p += n;
    }
    uint8_t body_hash[32];
    size_t hl;
    if (psa_hash_finish(&body_op, body_hash, sizeof(body_hash), &hl) != PSA_SUCCESS ||
        psa_hash_finish(&full_op, img->sha256, sizeof(img->sha256), &hl) != PSA_SUCCESS) {
        st = LAUNCHER_IMG_READ_ERR;
        goto out;
    }
    if (xsum != stored_xsum) {
        ESP_LOGW(TAG, "%s: checksum 0x%02x, image says 0x%02x", img->file, xsum, stored_xsum);
    } else if (h.hash_appended && memcmp(body_hash, stored_hash, sizeof(body_hash)) != 0) {
        ESP_LOGW(TAG, "%s: SHA-256 mismatch", img->file);
    } else {
        st = LAUNCHER_IMG_OK;
    }
out:
    psa_hash_abort(&body_op);
    psa_hash_abort(&full_op);
    free(buf);
    return st;
}

const char *launcher_chip_name(uint16_t chip_id)
{
    static const struct {
        uint16_t id;
        const char *name;
    } chips[] = {
        {ESP_CHIP_ID_ESP32, "ESP32"},       {ESP_CHIP_ID_ESP32S2, "ESP32-S2"}, {ESP_CHIP_ID_ESP32C3, "ESP32-C3"},
        {ESP_CHIP_ID_ESP32S3, "ESP32-S3"},  {ESP_CHIP_ID_ESP32C2, "ESP32-C2"}, {ESP_CHIP_ID_ESP32C6, "ESP32-C6"},
        {ESP_CHIP_ID_ESP32H2, "ESP32-H2"},  {ESP_CHIP_ID_ESP32P4, "ESP32-P4"}, {ESP_CHIP_ID_ESP32C5, "ESP32-C5"},
        {ESP_CHIP_ID_ESP32C61, "ESP32-C61"},
    };
    for (size_t i = 0; i < sizeof(chips) / sizeof(chips[0]); i++) {
        if (chips[i].id == chip_id) {
            return chips[i].name;
        }
    }
    static char other[16];
    snprintf(other, sizeof(other), "chip 0x%04x", chip_id);
    return other;
}

launcher_img_status_t launcher_install_check(const char *path, launcher_image_t *img)
{
    memset(img, 0, sizeof(*img));
    snprintf(img->path, sizeof(img->path), "%s", path);
    const char *slash = strrchr(path, '/');
    snprintf(img->file, sizeof(img->file), "%s", slash ? slash + 1 : path);

    struct stat st;
    FILE *f = fopen(path, "rb");
    if (!f || stat(path, &st) != 0) {
        img->status = LAUNCHER_IMG_READ_ERR;
    } else {
        img->status = check_file(f, (uint32_t)st.st_size, img);
    }
    if (f) {
        fclose(f);
    }
    if (img->status == LAUNCHER_IMG_OK) {
        ESP_LOGI(TAG, "%s: '%s' %s (IDF %s, %s %s), %" PRIu32 " KB%s", img->file, img->label, img->version,
                 img->idf_ver, img->date, img->time, img->image_len / 1024,
                 img->merged ? ", app from merged image" : "");
    } else {
        ESP_LOGW(TAG, "%s: %s (chip id %u)", img->file, launcher_img_status_str(img->status), img->chip_id);
    }
    return img->status;
}

static int by_file(const void *a, const void *b)
{
    return strcasecmp(((const launcher_image_t *)a)->file, ((const launcher_image_t *)b)->file);
}

int launcher_install_scan(const char *dir, launcher_image_t *out, int max)
{
    DIR *d = opendir(dir);
    if (!d) {
        ESP_LOGW(TAG, "can't open %s", dir);
        return -1;
    }
    int n = 0;
    struct dirent *e;
    char path[LAUNCHER_PATH_LEN];
    while (n < max && (e = readdir(d)) != NULL) {
        size_t l = strlen(e->d_name);
        if (e->d_type == DT_DIR || l < 5 || strcasecmp(e->d_name + l - 4, ".bin") != 0) {
            continue;
        }
        if (snprintf(path, sizeof(path), "%s/%s", dir, e->d_name) >= (int)sizeof(path)) {
            ESP_LOGW(TAG, "path too long, skipped: %s", e->d_name);
            continue;
        }
        launcher_install_check(path, &out[n++]);
    }
    closedir(d);
    qsort(out, n, sizeof(out[0]), by_file);
    return n;
}

// SHA-256 of the first `len` bytes of a partition.
static esp_err_t flash_sha256(const esp_partition_t *p, uint32_t len, uint8_t *buf, uint8_t out[32])
{
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    esp_err_t err = psa_hash_setup(&op, PSA_ALG_SHA_256) == PSA_SUCCESS ? ESP_OK : ESP_FAIL;
    for (uint32_t pos = 0; err == ESP_OK && pos < len;) {
        uint32_t n = len - pos < CHUNK ? len - pos : CHUNK;
        err = esp_partition_read(p, pos, buf, n);
        if (err == ESP_OK && psa_hash_update(&op, buf, n) != PSA_SUCCESS) {
            err = ESP_FAIL;
        }
        pos += n;
    }
    size_t hl;
    if (err == ESP_OK && psa_hash_finish(&op, out, 32, &hl) != PSA_SUCCESS) {
        err = ESP_FAIL;
    }
    psa_hash_abort(&op);
    return err;
}

bool launcher_install_same(const launcher_image_t *img, uint8_t ota_slot)
{
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_OTA(ota_slot), NULL);
    if (!p || img->status != LAUNCHER_IMG_OK || img->image_len > p->size) {
        return false;
    }
    esp_partition_pos_t pos = {.offset = p->address, .size = p->size};
    esp_image_metadata_t meta;
    if (esp_image_get_metadata(&pos, &meta) != ESP_OK || meta.image_len != img->image_len) {
        return false;
    }
    uint8_t *buf = malloc(CHUNK), sha[32];
    bool same = buf && flash_sha256(p, img->image_len, buf, sha) == ESP_OK &&
                memcmp(sha, img->sha256, sizeof(sha)) == 0;
    free(buf);
    return same;
}

esp_err_t launcher_install_write(const launcher_image_t *img, uint8_t ota_slot,
                                 launcher_progress_cb_t cb, void *ctx)
{
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_OTA(ota_slot), NULL);
    if (!p) {
        ESP_LOGE(TAG, "no ota_%u partition", ota_slot);
        return ESP_ERR_NOT_FOUND;
    }
    if (p == esp_ota_get_running_partition()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (img->status != LAUNCHER_IMG_OK) {
        return ESP_ERR_INVALID_ARG;
    }
    if (img->image_len > p->size) {
        ESP_LOGE(TAG, "%s: %" PRIu32 " KB doesn't fit ota_%u (%" PRIu32 " KB)", img->file,
                 img->image_len / 1024, ota_slot, p->size / 1024);
        return ESP_ERR_INVALID_SIZE;
    }

    // Re-check just before the erase: the card may have been swapped since the scan.
    launcher_image_t now;
    if (launcher_install_check(img->path, &now) != LAUNCHER_IMG_OK || now.image_len != img->image_len ||
        memcmp(now.sha256, img->sha256, sizeof(now.sha256)) != 0) {
        ESP_LOGE(TAG, "%s changed or unreadable since the scan, nothing written", img->file);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = ESP_OK;
    bool erased = false;
    uint32_t len = img->image_len;
    uint32_t hn = len < HEADER_SECTOR ? len : HEADER_SECTOR;
    uint8_t *buf = malloc(CHUNK), *hdr = malloc(HEADER_SECTOR);
    FILE *f = fopen(img->path, "rb");
    if (!buf || !hdr || !f) {
        err = !f ? ESP_ERR_NOT_FOUND : ESP_ERR_NO_MEM;
        goto out;
    }
    if (!read_at(f, img->offset, hdr, hn)) { // header in RAM before anything is erased
        err = ESP_FAIL;
        goto out;
    }

    if (cb) {
        cb(0, len, ctx); // erase next: seconds without progress
    }
    uint32_t erase_len = (len + p->erase_size - 1) & ~(p->erase_size - 1);
    ESP_LOGI(TAG, "ota_%u: erasing %" PRIu32 " KB", ota_slot, erase_len / 1024);
    err = esp_partition_erase_range(p, 0, erase_len);
    erased = true; // from here the header is gone: slot reads as empty until the very last write
    if (err != ESP_OK) {
        goto out;
    }

    if (fseek(f, (long)(img->offset + hn), SEEK_SET) != 0) {
        err = ESP_FAIL;
        goto out;
    }
    for (uint32_t pos = hn; pos < len;) {
        uint32_t n = len - pos < CHUNK ? len - pos : CHUNK;
        if (fread(buf, 1, n, f) != n) {
            ESP_LOGE(TAG, "SD read failed at %" PRIu32 " KB", pos / 1024);
            err = ESP_FAIL;
            goto out;
        }
        err = esp_partition_write(p, pos, buf, n);
        if (err != ESP_OK) {
            goto out;
        }
        pos += n;
        if (cb) {
            cb(pos, len, ctx);
        }
    }
    err = esp_partition_write(p, 0, hdr, hn);
    if (err != ESP_OK) {
        goto out;
    }

    // Verify: bytes in flash == file, then the same image check the bootloader does.
    uint8_t sha[32];
    err = flash_sha256(p, len, buf, sha);
    if (err == ESP_OK && memcmp(sha, img->sha256, sizeof(sha)) != 0) {
        ESP_LOGE(TAG, "read-back SHA-256 mismatch");
        err = ESP_ERR_INVALID_CRC;
    }
    if (err == ESP_OK) {
        esp_partition_pos_t ppos = {.offset = p->address, .size = p->size};
        esp_image_metadata_t meta;
        err = esp_image_verify(ESP_IMAGE_VERIFY, &ppos, &meta);
    }
    if (err == ESP_OK && cb) {
        cb(len, len, ctx);
    }

out:
    if (err != ESP_OK && erased) {
        esp_partition_erase_range(p, 0, p->erase_size); // no header: menu shows empty, never booted
        ESP_LOGE(TAG, "ota_%u left empty", ota_slot);
    }
    if (f) {
        fclose(f);
    }
    free(buf);
    free(hdr);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "ota_%u: '%s' %s installed and verified", ota_slot, img->label, img->version);
    } else {
        ESP_LOGE(TAG, "install into ota_%u failed: %s", ota_slot, esp_err_to_name(err));
    }
    return err;
}
