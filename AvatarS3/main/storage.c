// SPDX-License-Identifier: GPL-3.0-only
#include "platform.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_vfs_fat.h"
#include "nj2me/nj_zip.h"
#include "sys/sdstore.h"
#include "sys/audio.h"

// The shared J2ME file callbacks expect this VFS prefix. No SD driver is loaded.
static wl_handle_t wl = WL_INVALID_HANDLE;
static const char *const slots[] = {SDCARD_ROOT "/a.jar", SDCARD_ROOT "/b.jar"};
static int active = -1;
static uint32_t id;

const char *game_path(void) { return active < 0 ? NULL : slots[active]; }
uint32_t game_id(void) { return id; }
bool sdcard_io_begin(void) { return wl != WL_INVALID_HANDLE; }
void sdcard_io_end(void) {}
uint32_t sdcard_mount_gen(void) { return 1; }
const char *sdstore_dir(sdstore_kind_t k) { return SDCARD_ROOT "/layout"; }
bool sdstore_begin(void) {
    mkdir(sdstore_dir(SDS_J2ME), 0777);
    return sdcard_io_begin();
}
void sdstore_end(void) {}

esp_err_t sdstore_write(const char *path, const void *data, size_t len)
{
    FILE *f = fopen(path, "wb");
    if (!f) return ESP_FAIL;
    bool ok = fwrite(data, 1, len, f) == len;
    return fclose(f) == 0 && ok ? ESP_OK : ESP_FAIL;
}

// No sound device on the bare S3. p_pcm_open tests audio_ready first.
bool audio_ready(void) { return false; }
bool audio_acquire(const char *o, audio_preempt_cb_t cb, void *ctx) { return false; }
void audio_release(const char *o) {}
void audio_close(const char *o) {}
esp_err_t audio_open(const char *o, uint32_t r, uint8_t c) { return ESP_ERR_NOT_SUPPORTED; }
esp_err_t audio_write(const char *o, const int16_t *p, size_t n, uint32_t t) { return ESP_ERR_NOT_SUPPORTED; }

static void *alloc_ps(void *ctx, nj_size n) { return heap_caps_malloc(n, MALLOC_CAP_SPIRAM); }
static void free_ps(void *ctx, void *p) { free(p); }

static bool valid_midlet(const uint8_t *data, size_t len)
{
    if (len < 22 || len > MAX_JAR || memcmp(data, "PK\003\004", 4)) return false;
    nj_zip_alloc mem = {alloc_ps, free_ps, NULL};
    nj_zip *z = nj_zip_open(data, len, &mem);
    if (!z) return false;
    const nj_zip_entry *e = nj_zip_find_ci(z, "META-INF/MANIFEST.MF");
    bool ok = false;
    if (e && e->uncomp_size <= 16384) {
        nj_u4 size = 0;
        char *mf = nj_zip_extract_alloc(z, e, &mem, &size);
        char midlet[320], path[NJ_ZIP_NAME_MAX];
        if (mf && nj_manifest_get(mf, size, "MIDlet-1", midlet, sizeof(midlet)) == NJ_OK) {
            char *name = strrchr(midlet, ',');
            if (name) {
                ++name;
                name += strspn(name, " \t");
                name[strcspn(name, " \t\r\n")] = 0;
                for (char *p = name; *p; ++p) if (*p == '.') *p = '/';
                if (*name && snprintf(path, sizeof(path), "%s.class", name) < (int)sizeof(path))
                    ok = nj_zip_find(z, path) != NULL;
            }
        }
        free(mf);
    }
    nj_zip_close(z);
    return ok;
}

static bool file_crc(const char *path, uint32_t *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t block[1024];
    uint32_t crc = 0;
    size_t n, total = 0;
    while ((n = fread(block, 1, sizeof(block), f))) {
        crc = esp_rom_crc32_le(crc, block, n);
        total += n;
        if (total > MAX_JAR) break;
    }
    bool ok = feof(f) && !ferror(f) && total > 0 && total <= MAX_JAR;
    fclose(f);
    *out = crc;
    return ok;
}

// A failed upload never replaces the active slot. CRC also namespaces RMS by JAR.
esp_err_t install_jar(const uint8_t *data, size_t len)
{
    if (!valid_midlet(data, len)) return ESP_ERR_INVALID_ARG;
    int next = active == 0 ? 1 : 0;
    uint32_t crc = esp_rom_crc32_le(0, data, len), check;
    if (sdstore_write(slots[next], data, len) != ESP_OK ||
        !file_crc(slots[next], &check) || check != crc) return ESP_FAIL;
    if (nvs_set_u64(prefs, "game", ((uint64_t)crc << 8) | next) != ESP_OK ||
        nvs_commit(prefs) != ESP_OK) return ESP_FAIL;
    id = crc;
    active = next;
    return ESP_OK;
}

static bool blank_partition(void)
{
    const esp_partition_t *part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA,
                                                           ESP_PARTITION_SUBTYPE_DATA_FAT, "games");
    if (!part) return false;
    uint32_t block[256];
    for (size_t off = 0; off < part->size; off += sizeof(block)) {
        if (esp_partition_read(part, off, block, sizeof(block)) != ESP_OK) return false;
        for (int i = 0; i < 256; i++) if (block[i] != UINT32_MAX) return false;
    }
    return true;
}

bool storage_init(void)
{
    esp_vfs_fat_mount_config_t cfg = {
        .format_if_mount_failed = blank_partition(), .max_files = 8, .allocation_unit_size = 4096
    };
    if (esp_vfs_fat_spiflash_mount_rw_wl(SDCARD_ROOT, "games", &cfg, &wl) != ESP_OK)
        return false;
    uint64_t saved;
    if (nvs_get_u64(prefs, "game", &saved) == ESP_OK) {
        int slot = saved & 1;
        if (file_crc(slots[slot], &id) && id == (uint32_t)(saved >> 8)) active = slot;
        return true;
    }
#ifdef AVATAR_PRELOAD
    extern const uint8_t start[] asm("_binary_default_jar_start");
    extern const uint8_t end[] asm("_binary_default_jar_end");
    ESP_ERROR_CHECK_WITHOUT_ABORT(install_jar(start, end - start));
#endif
    return true;
}
