#include "store.h"
#include "clock.h"
#include "config.h"
#include "driver/sdspi_host.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "indicator.h"
#include "logic.h"
#include "sdmmc_cmd.h"
#include "version.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "store";
#define SD  "/sd"
#define INT "/int"
#define MB  (1024 * 1024ULL)
#define SD_ROOM    (120 * MB)                              /* 15 min: 15 MB of samples and up to 90 MB of CSV */
#define INT_ROOM   ((uint64_t)REC_FRAMES * 16 + 200 * 1024)
#define SYNC_BLOCKS 2                                      /* half a second */

static sdmmc_card_t *s_card;
static wl_handle_t s_wl = WL_INVALID_HANDLE;
static _Atomic int s_sd = SD_NONE;
static _Atomic bool s_int_ok, s_int_room, s_abort, s_writing;
static _Atomic uint32_t s_sd_mb, s_int_kb;
static const char *_Atomic s_step = "";
static SemaphoreHandle_t s_files;
static DMA_ATTR block_t s_a, s_b;

/* The SD file of the recording in progress */
static int s_fd = -1;
static uint32_t s_blocks, s_pos, s_crc;  /* blocks written, next frame, CRC of all frames */
static uint32_t s_lost_frames;           /* could not be saved */

bool store_lock(int ms) { return xSemaphoreTakeRecursive(s_files, pdMS_TO_TICKS(ms)) == pdTRUE; }
void store_unlock(void) { xSemaphoreGiveRecursive(s_files); }
sd_state_t store_sd(void) { return atomic_load(&s_sd); }
bool store_int_ok(void) { return atomic_load(&s_int_ok); }
bool store_int_room(void) { return atomic_load(&s_int_room); }
bool store_busy(void) { return atomic_load(&g_rec.active) && atomic_load(&g_rec.ended); }
void store_abort(void) { atomic_store(&s_abort, true); }
bool store_writing_ok(void) { return atomic_load(&s_writing); }
const char *store_step(void) { return s_step; }

/* ---- small file helpers ---- */
static void path(char *out, size_t size, const char *base, const char *name, const char *file) { snprintf(out, size, "%.8s/%.31s/%.16s", base, name, file); }

static cJSON *read_json(const char *base, const char *name)
{
    char p[96];
    path(p, sizeof(p), base, name, "test.json");
    char *t = read_file(p, 64 * 1024);
    cJSON *j = t ? cJSON_Parse(t) : NULL;
    free(t);
    return j;
}
static bool write_json(const char *base, const char *name, const cJSON *j)
{
    char p[96];
    path(p, sizeof(p), base, name, "test.json");
    char *t = cJSON_Print(j);
    bool ok = t && write_file(p, t);
    free(t);
    return ok;
}
static bool json_true(const cJSON *j, const char *obj, const char *key)
{
    const cJSON *o = cJSON_GetObjectItemCaseSensitive(j, obj);
    return cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, key));
}
static void replace(cJSON *j, const char *key, cJSON *v)
{
    cJSON_DeleteItemFromObjectCaseSensitive(j, key);
    cJSON_AddItemToObject(j, key, v);
}

bool store_name_ok(const char *n)
{
    size_t l = strlen(n);
    if (l < 3 || l > 30) return false;
    for (; *n; n++) if (!((*n >= '0' && *n <= '9') || (*n >= 'A' && *n <= 'Z') || *n == '_' || *n == '-')) return false;
    return true;
}
static bool is_dir(const char *base, const char *name)
{
    char p[96];
    struct stat st;
    snprintf(p, sizeof(p), "%.8s/%.31s", base, name);
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}
static bool remove_test(const char *base, const char *name)
{
    static const char *const F[] = {"data.csv", "data.bin", "test.json~", "test.json"};
    char p[96];
    for (int i = 0; i < 4; i++) { path(p, sizeof(p), base, name, F[i]); unlink(p); }
    snprintf(p, sizeof(p), "%.8s/%.31s", base, name);
    return rmdir(p) == 0;
}
static void space(void)
{
    uint64_t total, free_b;
    if (atomic_load(&s_int_ok) && esp_vfs_fat_info(INT, &total, &free_b) == ESP_OK) {
        atomic_store(&s_int_kb, free_b / 1024);
    }
    if (s_card && esp_vfs_fat_info(SD, &total, &free_b) == ESP_OK) {
        atomic_store(&s_sd_mb, free_b / MB);
        if (s_sd == SD_OK || s_sd == SD_FULL) atomic_store(&s_sd, free_b < SD_ROOM ? SD_FULL : SD_OK);
    }
}

/* ---- internal flash ---- */
/* The oldest test on internal flash that also has a verified SD copy, or false */
static bool oldest_removable(char *name, size_t size, uint32_t *kb)
{
    DIR *d = opendir(INT);
    struct dirent *e;
    bool found = false;
    *kb = 0;
    while (d && (e = readdir(d))) {
        if (e->d_type != DT_DIR || !store_name_ok(e->d_name)) continue;
        cJSON *j = read_json(INT, e->d_name);
        if (json_true(j, "copies", "sd_verified")) {
            char p[96];
            struct stat st;
            path(p, sizeof(p), INT, e->d_name, "data.bin");
            if (stat(p, &st) == 0) *kb += st.st_size / 1024;
            if (!found || strcmp(e->d_name, name) < 0) strlcpy(name, e->d_name, size);
            found = true;
        }
        cJSON_Delete(j);
    }
    if (d) closedir(d);
    return found;
}
static void int_room(void)
{
    char n[32];
    uint32_t kb;
    space();
    oldest_removable(n, sizeof(n), &kb);
    atomic_store(&s_int_room, s_int_ok && (uint64_t)(s_int_kb + kb) * 1024 >= INT_ROOM);
}
static bool int_make_room(uint64_t need)
{
    char n[32];
    uint32_t kb;
    for (;;) {
        space();
        if ((uint64_t)atomic_load(&s_int_kb) * 1024 >= need) return true;
        if (!oldest_removable(n, sizeof(n), &kb) || !remove_test(INT, n)) return false;
        ESP_LOGI(TAG, "removed %s from internal flash, its SD copy was verified", n);
    }
}

void store_init(void)
{
    s_files = xSemaphoreCreateRecursiveMutex();
    esp_vfs_fat_mount_config_t mc = {.format_if_mount_failed = true, .max_files = 6, .allocation_unit_size = 4096};
    esp_err_t e = esp_vfs_fat_spiflash_mount_rw_wl(INT, "storage", &mc, &s_wl);
    atomic_store(&s_int_ok, e == ESP_OK);
    ESP_LOGI(TAG, "internal flash: %s", esp_err_to_name(e));
}

/* ---- SD card ---- */
static void sd_close(void) { if (s_fd >= 0) close(s_fd); s_fd = -1; atomic_store(&s_writing, false); }
static void sd_drop(sd_state_t why)
{
    sd_close();
    if (s_card) { esp_vfs_fat_sdcard_unmount(SD, s_card); s_card = NULL; }
    if (atomic_exchange(&s_sd, why) == SD_OK) ESP_LOGW(TAG, "SD card lost");
}
static bool sd_test(void)
{
    uint32_t *w = (uint32_t *)s_b.text, *r = (uint32_t *)s_a.text;
    esp_fill_random(w, 512);
    memset(r, 0, 512);
    int fd = open(SD "/TEST.TMP", O_CREAT | O_TRUNC | O_WRONLY, 0666);
    if (fd < 0) return false;
    bool ok = write(fd, w, 512) == 512 && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    fd = open(SD "/TEST.TMP", O_RDONLY);
    if (fd < 0) return false;
    ok = ok && read(fd, r, 512) == 512 && !memcmp(w, r, 512);
    close(fd);
    unlink(SD "/TEST.TMP");
    return ok;
}
static bool sd_mount(void)
{
    static bool bus;
    if (!bus) {
        spi_bus_config_t b = {.mosi_io_num = PIN_SD_MOSI, .miso_io_num = PIN_SD_MISO, .sclk_io_num = PIN_SD_CLK,
                              .quadwp_io_num = -1, .quadhd_io_num = -1, .max_transfer_sz = 8192};
        if (spi_bus_initialize(SPI2_HOST, &b, SPI_DMA_CH_AUTO) != ESP_OK) return false;
        gpio_set_pull_mode(PIN_SD_MISO, GPIO_PULLUP_ONLY);
        bus = true;
    }
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    sdspi_device_config_t dev = SDSPI_DEVICE_CONFIG_DEFAULT();
    dev.gpio_cs = PIN_SD_CS;
    dev.host_id = SPI2_HOST;
    esp_vfs_fat_mount_config_t mc = {.max_files = 6, .allocation_unit_size = 32768};
    esp_err_t e = esp_vfs_fat_sdspi_mount(SD, &host, &dev, &mc, &s_card);
    if (e != ESP_OK) {
        s_card = NULL;
        atomic_store(&s_sd, e == ESP_ERR_TIMEOUT || e == ESP_ERR_NOT_FOUND || e == ESP_ERR_INVALID_RESPONSE ? SD_NONE : SD_FAULT);
        return false;
    }
    if (!sd_test()) { sd_drop(SD_FAULT); return false; }
    atomic_store(&s_sd, SD_OK);
    space();
    ESP_LOGI(TAG, "SD card ok, %lu MB free", (unsigned long)s_sd_mb);
    return true;
}

/* ---- the recording ---- */
cJSON *rec_header(void)
{
    record_t *r = &g_rec;
    char t[40];
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "name", r->name);
    cJSON_AddStringToObject(j, "status", "recording");
    cJSON_AddStringToObject(j, "version", VERSION_STRING);
    cJSON_AddNumberToObject(j, "format", FORMAT_VERSION);
    cJSON_AddNumberToObject(j, "rate_hz", FRAME_RATE_HZ);
    cJSON_AddStringToObject(j, "note", "Within a 1 ms frame pressure is sampled 0.3 ms after thrust. The pressure sensor updates every 0.1 s; short peaks may be missing.");
    if (r->clock_ok) {
        clock_iso(r->start_ms, t, sizeof(t));
        cJSON_AddStringToObject(j, "start", t);
        cJSON_AddNumberToObject(j, "start_unix_ms", r->start_ms);
    }
    cJSON *c = cJSON_AddObjectToObject(j, "clock");
    cJSON_AddStringToObject(c, "source", r->clock_ok ? "RTC" : "not set");
    cJSON_AddStringToObject(c, "last_set_by", clock_source_text(r->clock_src));
    if (r->clock_set) { clock_iso(r->clock_set * 1000, t, sizeof(t)); cJSON_AddStringToObject(c, "last_set", t); }
    cJSON_AddNumberToObject(j, "first_seq", r->first_seq);
    c = cJSON_AddObjectToObject(j, "calibration"); /* the values used in this test */
    cJSON_AddNumberToObject(c, "thrust_zero", r->cal.thrust_zero);
    cJSON_AddNumberToObject(c, "thrust_scale", r->cal.thrust_scale);
    cJSON_AddNumberToObject(c, "pressure_zero", r->cal.pressure_zero);
    cJSON_AddNumberToObject(c, "pressure_scale", r->cal.pressure_scale);
    cJSON_AddNumberToObject(c, "pressure_base", r->pressure_base);
    cJSON_AddStringToObject(c, "thrust", r->set.thrust_state == CAL_DONE ? "calibrated" : "not calibrated");
    cJSON_AddStringToObject(c, "pressure", r->set.pressure_state == CAL_DONE ? "calibrated" : r->set.pressure_state == CAL_NOMINAL ? "nominal, not calibrated" : "not calibrated");
    cJSON_AddNumberToObject(c, "excitation_v", round(r->exc_v * 1000) / 1000);
    cJSON_AddItemToObject(j, "settings", settings_to_json(&r->set));
    cJSON_AddItemToObject(j, "details", details_to_json(&r->det));
    cJSON *w = cJSON_AddArrayToObject(j, "warnings");
    for (int i = 0; i < r->n_warnings; i++) cJSON_AddItemToArray(w, cJSON_CreateString(r->warnings[i]));
    cJSON_AddBoolToObject(j, "thermocouple", r->tc);
    cJSON_AddNumberToObject(j, "battery_v", round(r->bat_v * 100) / 100);
    return j;
}

void store_new_name(char *out, size_t size, int64_t start_ms, bool clock_ok)
{
    char base[24];
    if (clock_ok) {
        clock_folder(start_ms, base, sizeof(base));
        strlcpy(out, base, size);
        for (int i = 2; i < 100 && (is_dir(INT, out) || is_dir(SD, out)); i++) snprintf(out, size, "%s_%d", base, i);
    } else {
        for (int i = 1; i < 10000; i++) {
            snprintf(out, size, "TEST_%04d", i);
            if (!is_dir(INT, out) && !is_dir(SD, out)) break;
        }
    }
}

static void text_block(block_t *b, const cJSON *j)
{
    memset(b, 0, sizeof(*b));
    char *t = cJSON_PrintUnformatted(j);
    size_t n = t ? strlen(t) : 0;
    if (n >= sizeof(b->text)) { /* cannot happen with these lengths, but never write half a JSON */
        free(t);
        t = strdup("{\"note\":\"header too long, see test.json\"}");
        n = strlen(t);
    }
    if (t) memcpy(b->text, t, n);
    free(t);
    block_seal(b, 0, n);
}
/* Up to 255 frames from frame `pos`; returns how many */
static uint32_t frame_block(block_t *b, uint32_t index, uint32_t pos, uint32_t end)
{
    memset(b, 0, sizeof(*b));
    uint32_t n = 0;
    while (n < BLOCK_FRAMES && pos + n < end && rec_read(pos + n, &b->frames[n])) n++;
    block_seal(b, index, n);
    return n;
}

static bool sd_begin(void)
{
    char p[96];
    snprintf(p, sizeof(p), SD "/%s", g_rec.name);
    if (mkdir(p, 0777) && errno != EEXIST) return false;
    cJSON *j = rec_header();
    text_block(&s_a, j);
    bool ok = write_json(SD, g_rec.name, j);
    cJSON_Delete(j);
    path(p, sizeof(p), SD, g_rec.name, "data.bin");
    s_fd = open(p, O_CREAT | O_TRUNC | O_RDWR, 0666);
    if (!ok || s_fd < 0 || write(s_fd, &s_a, BLOCK_SIZE) != BLOCK_SIZE || fsync(s_fd)) return false;
    s_blocks = 1;
    s_pos = s_crc = s_lost_frames = 0;
    atomic_store(&s_writing, true);
    return true;
}

/* Writes what is there. all: also a last block that is not full. false = card trouble */
static bool sd_write(bool all)
{
    uint32_t total = atomic_load(&g_rec.total);
    while (total - s_pos >= BLOCK_FRAMES || (all && s_pos < total)) {
        uint32_t n = frame_block(&s_a, s_blocks, s_pos, total);
        if (!n) { /* the card was away longer than the memory lasts */
            uint32_t skip = s_pos;
            frame_t f;
            while (s_pos < total && !rec_read(s_pos, &f)) s_pos += 1000;
            if (s_pos > total) s_pos = total;
            s_lost_frames += s_pos - skip;
            continue;
        }
        if (write(s_fd, &s_a, BLOCK_SIZE) != BLOCK_SIZE) return false;
        s_crc = crc32_update(s_crc, s_a.frames, n * sizeof(frame_t));
        s_pos += n;
        s_blocks++;
        if (s_blocks % SYNC_BLOCKS == 0 && fsync(s_fd)) return false;
        total = atomic_load(&g_rec.total);
    }
    return !all || fsync(s_fd) == 0;
}

/* One step while recording. The card may disappear and come back */
static void rec_step(void)
{
    static int64_t retry;
    int64_t now = esp_timer_get_time();
    if (s_fd < 0) {
        if (now < retry) return;
        retry = now + 3000000;
        if (!s_card && !sd_mount()) return;
        if (!sd_begin()) { sd_drop(SD_FAULT); return; }
    }
    if (!sd_write(false)) {
        ESP_LOGE(TAG, "writing to the SD card failed");
        sd_drop(SD_FAULT);
        retry = now + 1000000;
    }
}

static bool int_copy(uint32_t frames, uint32_t *crc)
{
    char p[96];
    uint64_t need = (uint64_t)(frames / BLOCK_FRAMES + 2) * BLOCK_SIZE + 150 * 1024;
    if (!atomic_load(&s_int_ok) || !int_make_room(need)) return false;
    snprintf(p, sizeof(p), INT "/%s", g_rec.name);
    if (mkdir(p, 0777) && errno != EEXIST) return false;
    path(p, sizeof(p), INT, g_rec.name, "data.bin");
    int fd = open(p, O_CREAT | O_TRUNC | O_RDWR, 0666);
    if (fd < 0) return false;
    cJSON *j = rec_header();
    text_block(&s_a, j);
    cJSON_Delete(j);
    bool ok = write(fd, &s_a, BLOCK_SIZE) == BLOCK_SIZE;
    *crc = 0;
    uint32_t idx = 1;
    for (uint32_t pos = 0; ok && pos < frames; idx++) {
        if (atomic_load(&s_abort)) { ok = false; break; }
        uint32_t n = frame_block(&s_a, idx, pos, frames);
        ok = n && write(fd, &s_a, BLOCK_SIZE) == BLOCK_SIZE;
        *crc = crc32_update(*crc, s_a.frames, n * sizeof(frame_t));
        pos += n;
    }
    ok = ok && fsync(fd) == 0 && lseek(fd, 0, SEEK_SET) == 0;
    for (uint32_t i = 0; ok && i < idx; i++) ok = read(fd, &s_a, BLOCK_SIZE) == BLOCK_SIZE && block_valid(&s_a, i);
    close(fd);
    if (!ok) remove_test(INT, g_rec.name);
    return ok;
}

/* Reads the SD file back and compares it with the memory */
static bool sd_verify(void)
{
    char p[96];
    path(p, sizeof(p), SD, g_rec.name, "data.bin");
    int fd = open(p, O_RDONLY);
    if (fd < 0) return false;
    uint32_t pos = 0, count = atomic_load(&g_rec.count);
    bool ok = true;
    for (uint32_t i = 0; ok && i < s_blocks; i++) {
        ok = read(fd, &s_a, BLOCK_SIZE) == BLOCK_SIZE && block_valid(&s_a, i);
        if (!ok || !i) continue;
        uint32_t n = s_a.head.count;
        if (!s_lost_frames && pos + n <= count) {
            frame_block(&s_b, i, pos, pos + n);
            ok = !memcmp(&s_a, &s_b, BLOCK_SIZE);
        }
        pos += n;
    }
    close(fd);
    return ok && pos + s_lost_frames == atomic_load(&g_rec.total);
}

/* ---- frames from a file ---- */
typedef struct { int fd; uint32_t block, frames; } file_src_t;
static bool file_get(void *ctx, uint32_t i, frame_t *out)
{
    file_src_t *s = ctx;
    uint32_t b = i / BLOCK_FRAMES + 1;
    if (i >= s->frames) return false;
    if (s->block != b) {
        if (lseek(s->fd, (off_t)b * BLOCK_SIZE, SEEK_SET) < 0 || read(s->fd, &s_b, BLOCK_SIZE) != BLOCK_SIZE || !block_valid(&s_b, b)) return false;
        s->block = b;
    }
    if (i % BLOCK_FRAMES >= s_b.head.count) return false;
    *out = s_b.frames[i % BLOCK_FRAMES];
    return true;
}
static bool mem_get(void *ctx, uint32_t i, frame_t *out) { return i < *(uint32_t *)ctx && rec_read(i, out); }

/* All blocks but the last hold 255 frames; only valid blocks at the start of the file count */
static bool file_open(file_src_t *s, const char *base, const char *name)
{
    char p[96];
    path(p, sizeof(p), base, name, "data.bin");
    s->fd = open(p, O_RDONLY);
    s->block = s->frames = 0;
    if (s->fd < 0) return false;
    for (uint32_t i = 0; read(s->fd, &s_b, BLOCK_SIZE) == BLOCK_SIZE && block_valid(&s_b, i); i++) if (i) s->frames += s_b.head.count;
    return true;
}

static calib_t json_calib(const cJSON *j)
{
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "calibration");
#define NUM(k) cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(c, k))
    calib_t k = {NUM("thrust_zero"), NUM("thrust_scale"), NUM("pressure_zero"), NUM("pressure_scale")};
    return k;
}

static bool write_csv(const char *name, const cJSON *j, frame_get_t get, void *ctx, uint32_t frames, bool saving)
{
    char p[96], line[160];
    path(p, sizeof(p), SD, name, "data.csv");
    int fd = open(p, O_CREAT | O_TRUNC | O_WRONLY, 0666);
    char *buf = heap_caps_malloc(16384 + 160, MALLOC_CAP_DMA);
    if (fd < 0 || !buf) { if (fd >= 0) close(fd); free(buf); return false; }
    calib_t c = json_calib(j);
    const cJSON *z = cJSON_GetObjectItemCaseSensitive(j, "time_zero"), *k = cJSON_GetObjectItemCaseSensitive(j, "clock");
    double t0 = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(z, "ms"));
    const char *zs = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(z, "source"));
    const char *st = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "start"));
    const char *cs = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "source"));
    const char *lb = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "last_set_by"));
    const char *ls = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(k, "last_set"));
    int n = snprintf(buf, 2048, "# start: %s\n# clock: %s, last set by %s %s\n# time_zero: %s\n" CSV_HEADER, st ? st : "unknown",
                     cs ? cs : "?", lb ? lb : "?", ls ? ls : "", zs ? zs : "none");
    bool ok = isfinite(t0);
    frame_t f;
    uint32_t first = 0;
    for (uint32_t i = 0; ok && i < frames && get(ctx, i, &f); i++) {
        if (!i) first = f.seq;
        int l = csv_line(line, &f, first, t0, &c);
        memcpy(buf + n, line, l);
        n += l;
        if (n >= 16384) {
            ok = write(fd, buf, 16384) == 16384;
            memcpy(buf, buf + 16384, n - 16384);
            n -= 16384;
            if (saving ? atomic_load(&s_abort) : logic_busy()) ok = false;
        }
    }
    ok = ok && write(fd, buf, n) == n;
    ok = close(fd) == 0 && ok;
    free(buf);
    if (!ok) unlink(p);
    return ok;
}

static void add_num(cJSON *j, const char *k, double v, int dec)
{
    double m = pow(10, dec);
    cJSON_AddNumberToObject(j, k, round(v * m) / m);
}

static void add_results(cJSON *j, const tracker_t *t, end_reason_t why, t0_source_t src, double t0_ms, const double *bw_ms,
                        const results_t *r, float bat_min, float load_max)
{
    replace(j, "status", cJSON_CreateString(why == END_ABORTED ? "ABORTED" : why == END_INTERRUPTED ? "interrupted" : "done"));
    replace(j, "reason", cJSON_CreateString(end_reason_text(why)));
    cJSON *z = cJSON_CreateObject();
    cJSON_AddStringToObject(z, "source", t0_text(src));
    cJSON_AddNumberToObject(z, "ms", t0_ms);
    replace(j, "time_zero", z);
    cJSON *a = cJSON_CreateArray();
    for (int i = 0; i < t->n_events; i++) {
        cJSON *e = cJSON_CreateObject();
        add_num(e, "t", (t->events[i].ms - t0_ms) / 1000, 3);
        cJSON_AddStringToObject(e, "text", event_text(t->events[i].id));
        cJSON_AddItemToArray(a, e);
    }
    replace(j, "events", a);
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "burn", r->burn);
    add_num(o, "peak_thrust_n", r->peak_thrust, 2);
    add_num(o, "peak_pressure_bar", r->peak_pressure, 2);
    if (r->burn) {
        add_num(o, "avg_thrust_n", r->avg_thrust, 2);
        add_num(o, "impulse_ns", r->impulse, 2);
        cJSON_AddStringToObject(o, "motor_class", r->motor_class);
        if (r->isp > 0) add_num(o, "isp_s", r->isp, 1);
        add_num(o, "avg_pressure_bar", r->avg_pressure, 2);
        add_num(o, "ignition_delay_s", r->ignition_delay, 3);
        add_num(o, "burn_time_s", r->burn_time, 3);
        add_num(o, "burn_end_s", r->burn_end, 3);
    }
    cJSON_AddBoolToObject(o, "thrust_at_least", r->thrust_at_least);
    cJSON_AddBoolToObject(o, "pressure_at_least", r->pressure_at_least);
    a = cJSON_AddArrayToObject(o, "break_wires");
    for (int i = 0; i < 4; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "wire", i + 1);
        if (t->bw_broke[i]) add_num(e, "t", ((bw_ms && !isnan(bw_ms[i]) ? bw_ms[i] : t->bw_first[i]) - t0_ms) / 1000, 6);
        cJSON_AddNumberToObject(e, "changes", t->bw_changes[i]);
        cJSON_AddItemToArray(a, e);
    }
    if (r->has_temp) { add_num(o, "max_temp_c", r->max_temp, 2); add_num(o, "max_temp_s", r->max_temp_time, 1); }
    cJSON_AddNumberToObject(o, "lost_samples", r->lost);
    if (bat_min > 0) add_num(o, "battery_min_v", bat_min, 2);
    if (load_max > 0) add_num(o, "peak_load_n", load_max, 1);
    replace(j, "results", o);
}

static void step(const char *s) { s_step = s; ESP_LOGI(TAG, "%s", s); }

/* After the recording (FSD 6.1). Internal flash first: it does not depend on the card at all */
static void finalize(void)
{
    record_t *r = &g_rec;
    uint32_t total = atomic_load(&r->total), count = atomic_load(&r->count), int_crc = 0;

    step("Writing the last samples to the SD card");
    bool sd = false;
    for (int i = 0; i < 2 && !sd; i++) {
        if (s_fd < 0 && ((!s_card && !sd_mount()) || !sd_begin())) { sd_drop(s_card ? SD_FAULT : atomic_load(&s_sd)); break; }
        sd = sd_write(true);
        if (!sd) sd_drop(SD_FAULT);
    }
    bool sd_all = sd && !s_lost_frames;
    if (!sd) atomic_store(&s_abort, false); /* the only copy so far is in memory: take the time to save it */

    step("Saving to internal flash");
    bool in = int_copy(count, &int_crc);

    bool verified = false;
    if (sd) {
        step("Checking the SD card");
        sd_close();
        verified = sd_verify();
        for (int i = 0; !verified && i < 2 && total == count; i++) {
            ESP_LOGW(TAG, "SD copy damaged: writing it again");
            if (!sd_begin() || !sd_write(true)) { sd_drop(SD_FAULT); sd = false; break; }
            sd_close();
            verified = sd_verify();
        }
        sd_all = sd && !s_lost_frames;
    }

    step("Calculating");
    results_t res;
    results_compute(&res, mem_get, &count, count, &r->cal, r->t0_ms, r->set.thrust_start_n, r->det.propellant_g / 1000);
    cJSON *j = rec_header();
    add_results(j, &r->tr, r->why, r->tr.t0_source, r->t0_ms, r->bw_ms, &res, r->bat_min, r->peak_load_n);
    cJSON_AddNumberToObject(j, "frames", sd_all ? total : count);
    cJSON_AddNumberToObject(j, "crc32", sd_all ? s_crc : in ? int_crc : 0);
    cJSON *c = cJSON_AddObjectToObject(j, "copies");
    cJSON_AddBoolToObject(c, "sd", sd);
    cJSON_AddBoolToObject(c, "sd_verified", verified && sd_all);
    cJSON_AddBoolToObject(c, "internal", in);
    cJSON_AddNumberToObject(c, "internal_frames", in ? count : 0);
    if (sd && !write_json(SD, r->name, j)) { sd = false; sd_drop(SD_FAULT); }
    if (in) {
        if (!sd) { replace(c, "sd", cJSON_CreateFalse()); replace(c, "sd_verified", cJSON_CreateFalse()); }
        in = write_json(INT, r->name, j);
    }
    if (sd || in) indicator_sound(SOUND_SAVED);
    ESP_LOGI(TAG, "%s: SD %s, internal %s", r->name, verified ? "verified" : sd ? "NOT VERIFIED" : "MISSING", in ? "ok" : "MISSING");

    if (sd && !atomic_load(&s_abort)) {
        step("Making the CSV file");
        /* Beyond the memory the samples are only on the card */
        file_src_t src = {.fd = -1};
        if (total == count) write_csv(r->name, j, mem_get, &count, count, true);
        else if (file_open(&src, SD, r->name)) write_csv(r->name, j, file_get, &src, src.frames, true);
        if (src.fd >= 0) close(src.fd);
    }
    cJSON_Delete(j);

    if (r->peak_load_n > r->set.load_cell_safe_n) {
        settings_t s = settings_get();
        s.cell_check = true;
        settings_set(&s);
    }
    int_room();
    s_step = "";
    atomic_store(&s_abort, false);
    atomic_store(&r->active, false);
}

/* A test that was cut off by a crash or power loss: work out the results from the file */
static void recover(const char *name)
{
    cJSON *j = read_json(SD, name);
    const char *st = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(j, "status"));
    file_src_t src = {.fd = -1};
    if (st && !strcmp(st, "recording") && file_open(&src, SD, name)) {
        ESP_LOGW(TAG, "%s was interrupted, %lu frames", name, (unsigned long)src.frames);
        settings_t s = settings_get();
        settings_from_json(&s, cJSON_GetObjectItemCaseSensitive(j, "settings"));
        calib_t c = json_calib(j);
        double pb = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "calibration"), "pressure_base"));
        tracker_cfg_t tc = settings_tracker(&s);
        static tracker_t t;
        frame_t f;
        uint32_t first = 0;
        uint32_t crc = 0;
        for (uint32_t i = 0; i < src.frames && file_get(&src, i, &f) && !logic_armed(); i++) {
            if (!i) { first = f.seq; tracker_init(&t, &tc, false, f.digital & DIG_BW_MASK); }
            crc = crc32_update(crc, &f, sizeof(f));
            tracker_in_t in = {.ms = f.seq - first, .thrust = (get24(f.thrust) - c.thrust_zero) * c.thrust_scale,
                .pressure = (get24(f.pres) - pb) * c.pressure_scale, .temp = NAN, .bw = f.digital & DIG_BW_MASK,
                .trig = (f.digital & DIG_TRIG) && (f.digital & DIG_ARMED), .ign = f.digital & DIG_IGN, .armed = f.digital & DIG_ARMED, .connected = f.digital & DIG_RLC};
            tracker_step(&t, &in);
        }
        if (src.frames && !logic_armed()) {
            double t0 = t.t0_source ? t.t0 : PRE_FRAMES;
            const cJSON *d = cJSON_GetObjectItemCaseSensitive(j, "details");
            details_t det = {0};
            if (d) details_from_json(&det, d);
            results_t res;
            results_compute(&res, file_get, &src, src.frames, &c, t0, s.thrust_start_n, det.propellant_g / 1000);
            add_results(j, &t, END_INTERRUPTED, t.t0_source, t0, NULL, &res, 0, 0);
            replace(j, "frames", cJSON_CreateNumber(src.frames));
            replace(j, "crc32", cJSON_CreateNumber(crc));
            cJSON *k = cJSON_CreateObject();
            cJSON_AddBoolToObject(k, "sd", true);
            cJSON_AddBoolToObject(k, "sd_verified", true);
            cJSON_AddBoolToObject(k, "internal", false);
            replace(j, "copies", k);
            write_json(SD, name, j);
            write_csv(name, j, file_get, &src, src.frames, false);
        }
    }
    if (src.fd >= 0) close(src.fd);
    cJSON_Delete(j);
}
static void recover_all(void)
{
    DIR *d = opendir(SD);
    struct dirent *e;
    char last[2][32] = {"", ""}; /* with and without a date */
    /* Only the newest can be unfinished: every start does this */
    while (d && (e = readdir(d))) {
        if (e->d_type != DT_DIR || !store_name_ok(e->d_name)) continue;
        char *l = last[!strncmp(e->d_name, "TEST_", 5)];
        if (strcmp(e->d_name, l) > 0) strlcpy(l, e->d_name, 32);
    }
    if (d) closedir(d);
    for (int i = 0; i < 2; i++) if (last[i][0]) recover(last[i]);
}

static void task(void *arg)
{
    int64_t next = 0;
    bool recovered = false;
    uint32_t cur = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(20));
        bool active = atomic_load(&g_rec.active);
        if (active) {
            store_lock(10000); /* a download stops by itself as soon as the RLC is armed */
            if (g_rec.id != cur) {
                cur = g_rec.id;
                atomic_store(&s_abort, false);
                s_fd = -1;
                store_new_name(g_rec.name, sizeof(g_rec.name), g_rec.start_ms, g_rec.clock_ok);
            }
            if (atomic_load(&g_rec.ended)) finalize();
            else rec_step();
            store_unlock();
            next = 0;
            continue;
        }
        int64_t now = esp_timer_get_time();
        if (now < next || logic_armed() || !store_lock(0)) continue;
        if (!s_card) sd_mount();
        else if (sdmmc_get_status(s_card) != ESP_OK) sd_drop(SD_NONE);
        else space();
        if (s_card && !recovered) { recovered = true; recover_all(); }
        store_unlock();
        next = esp_timer_get_time() + 2000000;
    }
}

void store_start(void)
{
    /* Without a card these report the same error every 2 s */
    esp_log_level_set("sdmmc_common", ESP_LOG_NONE);
    esp_log_level_set("sdmmc_sd", ESP_LOG_NONE);
    esp_log_level_set("vfs_fat_sdmmc", ESP_LOG_NONE);
    esp_log_level_set("sdspi_transaction", ESP_LOG_NONE);
    int_room();
    sd_mount();
    xTaskCreatePinnedToCore(task, "store", 10240, NULL, PRIO_STORE, NULL, 0);
}

/* ---- for the web server ---- */
static void list_dir(cJSON *list, const char *base, const char *key)
{
    DIR *d = opendir(base);
    struct dirent *e;
    while (d && (e = readdir(d)) && !logic_busy()) {
        if (e->d_type != DT_DIR || !store_name_ok(e->d_name)) continue;
        cJSON *o = cJSON_GetObjectItemCaseSensitive(list, e->d_name);
        if (!o) {
            o = cJSON_AddObjectToObject(list, e->d_name);
            cJSON *j = read_json(base, e->d_name);
            static const char *const KEYS[] = {"status", "reason", "start", "frames"};
            for (int i = 0; i < 4; i++) {
                cJSON *v = cJSON_DetachItemFromObjectCaseSensitive(j, KEYS[i]);
                if (v) cJSON_AddItemToObject(o, KEYS[i], v);
            }
            const cJSON *det = cJSON_GetObjectItemCaseSensitive(j, "details"), *res = cJSON_GetObjectItemCaseSensitive(j, "results");
            const char *n = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(det, "name")), *m = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(det, "motor")),
                       *k = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(res, "motor_class"));
            cJSON_AddStringToObject(o, "title", n ? n : "");
            cJSON_AddStringToObject(o, "motor", m ? m : "");
            if (k) cJSON_AddStringToObject(o, "motor_class", k);
            cJSON_AddBoolToObject(o, "verified", json_true(j, "copies", "sd_verified"));
            cJSON_Delete(j);
        }
        cJSON_AddBoolToObject(o, key, true);
    }
    if (d) closedir(d);
}
cJSON *store_list(void)
{
    if (!store_lock(3000)) return NULL;
    cJSON *l = cJSON_CreateObject();
    if (s_card) list_dir(l, SD, "sd");
    if (s_int_ok) list_dir(l, INT, "int");
    store_unlock();
    return l;
}
const char *store_delete(const char *name, const char *store)
{
    if (!store_name_ok(name)) return "wrong name";
    if (!store_lock(3000)) return "busy";
    bool ok = remove_test(!strcmp(store, "sd") ? SD : INT, name);
    int_room();
    store_unlock();
    return ok ? NULL : "could not delete";
}

const char *store_restore(const char *name)
{
    if (!store_name_ok(name)) return "wrong name";
    if (!store_lock(3000)) return "busy";
    const char *err = NULL;
    char a[96], b[96];
    cJSON *j = read_json(INT, name);
    file_src_t src = {.fd = -1};
    int fd = -1;
    if (!s_card) err = "no SD card";
    else if (!j) err = "no copy on internal flash";
    else if (is_dir(SD, name)) err = "already on the SD card; delete that copy first";
    if (!err) {
        snprintf(b, sizeof(b), SD "/%s", name);
        mkdir(b, 0777);
        path(a, sizeof(a), INT, name, "data.bin");
        path(b, sizeof(b), SD, name, "data.bin");
        int in = open(a, O_RDONLY);
        fd = open(b, O_CREAT | O_TRUNC | O_WRONLY, 0666);
        int n = 0;
        bool ok = in >= 0 && fd >= 0;
        while (ok && !logic_busy() && (n = read(in, &s_a, BLOCK_SIZE)) == BLOCK_SIZE) ok = write(fd, &s_a, BLOCK_SIZE) == BLOCK_SIZE;
        if (in >= 0) close(in);
        if (fd >= 0) ok = close(fd) == 0 && ok;
        if (!ok || n) err = "copying failed";
    }
    if (!err) {
        uint32_t frames = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(j, "copies"), "internal_frames"));
        bool good = file_open(&src, SD, name) && src.frames == frames;
        cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "copies");
        replace(c, "sd", cJSON_CreateBool(good));
        replace(c, "sd_verified", cJSON_CreateBool(good));
        if (!good || !write_json(SD, name, j) || !write_json(INT, name, j)) err = "the copy is not correct";
        else write_csv(name, j, file_get, &src, src.frames, false);
        if (src.fd >= 0) close(src.fd);
    }
    if (err && j && strcmp(err, "already on the SD card; delete that copy first")) remove_test(SD, name);
    cJSON_Delete(j);
    int_room();
    store_unlock();
    return err;
}

const char *store_details(const char *name, const cJSON *details)
{
    if (!store_name_ok(name)) return "wrong name";
    if (!store_lock(3000)) return "busy";
    static const char *const B[] = {SD, INT};
    int done = 0;
    for (int i = 0; i < 2; i++) {
        cJSON *j = i == 0 && !s_card ? NULL : read_json(B[i], name);
        if (!j) continue;
        details_t d = {0};
        details_from_json(&d, cJSON_GetObjectItemCaseSensitive(j, "details"));
        details_from_json(&d, details);
        replace(j, "details", details_to_json(&d));
        cJSON *r = cJSON_GetObjectItemCaseSensitive(j, "results"), *imp = cJSON_GetObjectItemCaseSensitive(r, "impulse_ns");
        if (imp) {
            cJSON_DeleteItemFromObjectCaseSensitive(r, "isp_s");
            if (d.propellant_g > 0) add_num(r, "isp_s", imp->valuedouble / (d.propellant_g / 1000 * 9.80665), 1);
        }
        if (write_json(B[i], name, j)) done++;
        cJSON_Delete(j);
    }
    store_unlock();
    return done ? NULL : "test not found";
}

/* For a test made without a valid clock */
const char *store_set_date(const char *name, int64_t start_ms)
{
    if (!store_name_ok(name) || strncmp(name, "TEST_", 5)) return "this test already has a date";
    if (!store_lock(3000)) return "busy";
    char n[32], a[64], b[64], t[40];
    static const char *const B[] = {SD, INT};
    store_new_name(n, sizeof(n), start_ms, true);
    clock_iso(start_ms, t, sizeof(t));
    int done = 0;
    for (int i = 0; i < 2; i++) {
        cJSON *j = i == 0 && !s_card ? NULL : read_json(B[i], name);
        if (!j) continue;
        replace(j, "name", cJSON_CreateString(n));
        replace(j, "start", cJSON_CreateString(t));
        replace(j, "start_unix_ms", cJSON_CreateNumber(start_ms));
        cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "clock");
        if (c) replace(c, "source", cJSON_CreateString("entered by hand"));
        snprintf(a, sizeof(a), "%s/%s", B[i], name);
        snprintf(b, sizeof(b), "%s/%s", B[i], n);
        if (write_json(B[i], name, j) && rename(a, b) == 0) done++;
        cJSON_Delete(j);
    }
    store_unlock();
    return done ? NULL : "test not found";
}

void store_add_status(cJSON *j)
{
    static const char *const S[] = {"none", "fault", "full", "ok"};
    cJSON *o = cJSON_AddObjectToObject(j, "storage");
    cJSON_AddStringToObject(o, "sd", S[atomic_load(&s_sd)]);
    cJSON_AddNumberToObject(o, "sd_free_mb", atomic_load(&s_sd_mb));
    cJSON_AddBoolToObject(o, "sd_writing", atomic_load(&s_writing));
    cJSON_AddBoolToObject(o, "int_ok", atomic_load(&s_int_ok));
    cJSON_AddNumberToObject(o, "int_free_kb", atomic_load(&s_int_kb));
    cJSON_AddStringToObject(o, "step", s_step);
}
