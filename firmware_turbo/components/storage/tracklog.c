/*
 * =============================================================================
 *  tracklog.c  -  location log file on the FAT partition
 * =============================================================================
 *
 *  The "storage" partition (see partitions.csv) is formatted as FAT, the same
 *  file system a USB stick uses, with a "wear levelling" layer underneath
 *  that spreads writes over the flash. After mounting, normal C file
 *  functions (fopen, fwrite, fread) work on paths starting with /data.
 *
 *  The log is a plain array of 16-byte track_point_t records, so point N
 *  is at byte N * 16. No index or database is needed.
 * =============================================================================
 */
#include "tracklog.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "esp_vfs_fat.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "tracklog";

#define MOUNT   "/data"
#define PATH    MOUNT "/track.bin"
#define TMP     MOUNT "/track.tmp"
#define MAX_POINTS  48000u          /* ~768 KB, leaves room for FAT itself */

static SemaphoreHandle_t s_lock;
static uint32_t s_count;
static bool     s_ok;

esp_err_t tracklog_init(void)
{
    s_lock = xSemaphoreCreateMutex();

    const esp_vfs_fat_mount_config_t cfg = {
        .format_if_mount_failed = true,      /* first boot: make a fresh FAT */
        .max_files              = 3,
        .allocation_unit_size   = 4096,
    };
    wl_handle_t wl;
    esp_err_t err = esp_vfs_fat_spiflash_mount_rw_wl(MOUNT, "storage", &cfg, &wl);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "mount failed: %s", esp_err_to_name(err));
        return err;
    }
    struct stat st;
    s_count = (stat(PATH, &st) == 0) ? (uint32_t)(st.st_size / sizeof(track_point_t)) : 0;
    s_ok = true;
    ESP_LOGI(TAG, "mounted %s, %lu points logged", MOUNT, (unsigned long)s_count);
    return ESP_OK;
}

/* Keep the newest half when the log is full. */
static void drop_oldest_half(void)
{
    FILE *in = fopen(PATH, "rb");
    FILE *out = fopen(TMP, "wb");
    if (!in || !out) {
        if (in) fclose(in);
        if (out) fclose(out);
        return;
    }
    fseek(in, (long)(s_count / 2) * (long)sizeof(track_point_t), SEEK_SET);
    track_point_t buf[32];
    size_t n;
    uint32_t kept = 0;
    while ((n = fread(buf, sizeof(track_point_t), 32, in)) > 0) {
        fwrite(buf, sizeof(track_point_t), n, out);
        kept += n;
    }
    fclose(in);
    fclose(out);
    unlink(PATH);
    rename(TMP, PATH);
    s_count = kept;
    ESP_LOGW(TAG, "log full: kept newest %lu points", (unsigned long)kept);
}

esp_err_t tracklog_append(const track_point_t *p)
{
    if (!s_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_count >= MAX_POINTS) {
        drop_oldest_half();
    }
    FILE *f = fopen(PATH, "ab");
    esp_err_t err = ESP_FAIL;
    if (f) {
        if (fwrite(p, sizeof(*p), 1, f) == 1) {
            s_count++;
            err = ESP_OK;
        }
        fclose(f);                         /* fclose flushes to flash */
    }
    xSemaphoreGive(s_lock);
    return err;
}

uint32_t tracklog_count(void) { return s_count; }

uint32_t tracklog_free_points(void)
{
    return (s_count < MAX_POINTS) ? MAX_POINTS - s_count : 0;
}

int tracklog_read(uint32_t index, track_point_t *out, int max)
{
    if (!s_ok || index >= s_count || max <= 0) {
        return 0;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    int n = 0;
    FILE *f = fopen(PATH, "rb");
    if (f) {
        fseek(f, (long)index * (long)sizeof(track_point_t), SEEK_SET);
        n = (int)fread(out, sizeof(track_point_t), (size_t)max, f);
        fclose(f);
    }
    xSemaphoreGive(s_lock);
    return n;
}

bool tracklog_last(track_point_t *out)
{
    return s_count > 0 && tracklog_read(s_count - 1, out, 1) == 1;
}

esp_err_t tracklog_clear(void)
{
    if (!s_ok) {
        return ESP_ERR_INVALID_STATE;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    unlink(PATH);
    s_count = 0;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "log cleared");
    return ESP_OK;
}
