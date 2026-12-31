#include "settings.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static const char *TAG = "settings";
#define F_SET  "/int/settings.json"
#define F_OLD  "/int/settings.old"
#define F_NEXT "/int/next.json"
#define F_CAL  "/int/calibration.jsonl"

const char *settings_note;
static settings_t s_set;
static details_t s_det;
static SemaphoreHandle_t s_lock;

/* Without a calibration: the values from the datasheets */
static const settings_t DEFAULTS = {
    .cal = {.thrust_scale = 392.4 / 1073741.7,                       /* 2 mV/V, 5 V, 40 kg = 10 mV at gain 64 */
            .pressure_zero = 805306.3, .pressure_scale = 160 / 3221225.1}, /* 4-20 mA in 120 ohm, 0-160 bar */
    .thrust_start_n = 20, .pressure_start_bar = 5, .min_record_s = 60, .max_record_s = 300,
    .end_level_pct = 10, .end_stable_pct = 3, .post_burn_s = 20,
    .load_cell_rated_n = 392, .load_cell_safe_n = 470, .pressure_range_bar = 160, .battery_min_v = 10.5,
    .timezone = "CET-1CEST,M3.5.0,M10.5.0/3"};

static const struct { const char *key; size_t off; float min, max; } FLOATS[] = {
#define F(k, lo, hi) {#k, offsetof(settings_t, k), lo, hi}
    F(thrust_start_n, 1, 400), F(pressure_start_bar, .5, 100), F(min_record_s, 5, 300), F(max_record_s, 30, 300),
    F(end_level_pct, 1, 50), F(end_stable_pct, .5, 50), F(post_burn_s, 5, 120), F(load_cell_rated_n, 1, 100000),
    F(load_cell_safe_n, 1, 100000), F(pressure_range_bar, 1, 1000), F(battery_min_v, 6, 12.6)};
static const struct { const char *key; size_t off; } DOUBLES[] = {
#define D(k, m) {k, offsetof(settings_t, m)}
    D("thrust_zero", cal.thrust_zero), D("thrust_scale", cal.thrust_scale), D("thrust_cal_zero", thrust_cal_zero),
    D("pressure_zero", cal.pressure_zero), D("pressure_scale", cal.pressure_scale)};
#define N(a) (sizeof(a) / sizeof((a)[0]))
#define AT(s, type, o) ((type *)((char *)(s) + (o)))
static const char *const CAL_TEXT[] = {"none", "nominal", "calibrated"};

bool write_file(const char *path, const char *text)
{
    char tmp[96];
    snprintf(tmp, sizeof(tmp), "%s~", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return false;
    size_t n = strlen(text);
    bool ok = fwrite(text, 1, n, f) == n && fflush(f) == 0 && fsync(fileno(f)) == 0;
    ok = fclose(f) == 0 && ok;
    if (!ok) { unlink(tmp); return false; }
    unlink(path);
    return rename(tmp, path) == 0;
}

char *read_file(const char *path, size_t max)
{
    FILE *f = fopen(path, "r");
    if (!f) return NULL;
    struct stat st;
    char *b = NULL;
    if (fstat(fileno(f), &st) == 0 && st.st_size > 0 && st.st_size <= (long)max && (b = heap_caps_malloc(st.st_size + 1, MALLOC_CAP_SPIRAM))) {
        size_t n = fread(b, 1, st.st_size, f);
        b[n] = 0;
    }
    fclose(f);
    return b;
}

cJSON *settings_to_json(const settings_t *s)
{
    cJSON *j = cJSON_CreateObject();
    for (int i = 0; i < N(DOUBLES); i++) cJSON_AddNumberToObject(j, DOUBLES[i].key, *AT(s, double, DOUBLES[i].off));
    for (int i = 0; i < N(FLOATS); i++) cJSON_AddNumberToObject(j, FLOATS[i].key, round(*AT(s, float, FLOATS[i].off) * 1000) / 1000);
    cJSON_AddStringToObject(j, "thrust_state", CAL_TEXT[s->thrust_state]);
    cJSON_AddStringToObject(j, "pressure_state", CAL_TEXT[s->pressure_state]);
    cJSON_AddStringToObject(j, "thrust_date", s->thrust_date);
    cJSON_AddStringToObject(j, "pressure_date", s->pressure_date);
    cJSON_AddStringToObject(j, "timezone", s->timezone);
    cJSON_AddBoolToObject(j, "cell_check", s->cell_check);
    return j;
}

static void get_str(const cJSON *j, const char *key, char *out, size_t size)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
    if (cJSON_IsString(v)) {
        strlcpy(out, v->valuestring, size);
        /* Do not leave half a UTF-8 character at the cut */
        size_t n = strlen(out);
        if (n == size - 1) {
            while (n && ((unsigned char)out[n - 1] & 0xC0) == 0x80) n--;
            if (n && ((unsigned char)out[n - 1] & 0x80)) n--;
            out[n] = 0;
        }
    }
}
static cal_state_t get_state(const cJSON *j, const char *key, cal_state_t old)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, key);
    if (cJSON_IsString(v)) for (int i = 0; i < 3; i++) if (!strcmp(v->valuestring, CAL_TEXT[i])) return i;
    return old;
}

/* Missing keys keep their value. *s changes only if everything is right */
const char *settings_from_json(settings_t *s, const cJSON *j)
{
    static char err[96];
    settings_t n = *s;
    if (!cJSON_IsObject(j)) return "not a settings file";
    for (int i = 0; i < N(DOUBLES); i++) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, DOUBLES[i].key);
        if (v && (!cJSON_IsNumber(v) || !isfinite(v->valuedouble))) { snprintf(err, sizeof(err), "%s is not a number", DOUBLES[i].key); return err; }
        if (v) *AT(&n, double, DOUBLES[i].off) = v->valuedouble;
    }
    for (int i = 0; i < N(FLOATS); i++) {
        const cJSON *v = cJSON_GetObjectItemCaseSensitive(j, FLOATS[i].key);
        if (v && (!cJSON_IsNumber(v) || !(v->valuedouble >= FLOATS[i].min - 1e-6 && v->valuedouble <= FLOATS[i].max + 1e-3))) {
            snprintf(err, sizeof(err), "%s must be %g to %g", FLOATS[i].key, FLOATS[i].min, FLOATS[i].max);
            return err;
        }
        if (v) *AT(&n, float, FLOATS[i].off) = v->valuedouble;
    }
    if (n.cal.thrust_scale == 0 || n.cal.pressure_scale == 0) return "a scale cannot be 0";
    if (n.min_record_s > n.max_record_s) return "min_record_s is larger than max_record_s";
    n.thrust_state = get_state(j, "thrust_state", n.thrust_state);
    n.pressure_state = get_state(j, "pressure_state", n.pressure_state);
    get_str(j, "thrust_date", n.thrust_date, sizeof(n.thrust_date));
    get_str(j, "pressure_date", n.pressure_date, sizeof(n.pressure_date));
    get_str(j, "timezone", n.timezone, sizeof(n.timezone));
    const cJSON *c = cJSON_GetObjectItemCaseSensitive(j, "cell_check");
    if (cJSON_IsBool(c)) n.cell_check = cJSON_IsTrue(c);
    *s = n;
    return NULL;
}

static bool load(const char *path)
{
    char *t = read_file(path, 8192);
    cJSON *j = t ? cJSON_Parse(t) : NULL;
    settings_t s = DEFAULTS;
    bool ok = j && !settings_from_json(&s, j);
    if (ok) s_set = s;
    cJSON_Delete(j);
    free(t);
    return ok;
}

static void use_tz(void) { setenv("TZ", s_set.timezone, 1); tzset(); }

void settings_init(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_set = DEFAULTS;
    struct stat st;
    bool have = stat(F_SET, &st) == 0, old = stat(F_OLD, &st) == 0;
    if (!load(F_SET)) {
        if (load(F_OLD)) settings_note = "Settings file damaged: previous version used";
        else if (have || old) settings_note = "Settings files damaged: defaults used, calibration lost";
    }
    if (settings_note) ESP_LOGW(TAG, "%s", settings_note);
    use_tz();
    char *t = read_file(F_NEXT, 4096);
    cJSON *j = t ? cJSON_Parse(t) : NULL;
    if (j) details_from_json(&s_det, j);
    cJSON_Delete(j);
    free(t);
}

settings_t settings_get(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    settings_t s = s_set;
    xSemaphoreGive(s_lock);
    return s;
}

bool settings_set(const settings_t *s)
{
    cJSON *j = settings_to_json(s);
    char *t = cJSON_Print(j);
    cJSON_Delete(j);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_set = *s;
    use_tz();
    bool ok = t && write_file(F_SET ".new", t);
    if (ok) {
        if (!settings_note) { unlink(F_OLD); rename(F_SET, F_OLD); } /* never replace a good old file by a damaged one */
        unlink(F_SET);
        ok = rename(F_SET ".new", F_SET) == 0;
        if (ok) settings_note = NULL;
    }
    xSemaphoreGive(s_lock);
    free(t);
    return ok;
}

tracker_cfg_t settings_tracker(const settings_t *s)
{
    return (tracker_cfg_t){.thrust_start_n = s->thrust_start_n, .pressure_start_bar = s->pressure_start_bar,
        .end_level_pct = s->end_level_pct, .end_stable_pct = s->end_stable_pct, .min_record_ms = s->min_record_s * 1000,
        .max_record_ms = s->max_record_s * 1000, .post_burn_ms = s->post_burn_s * 1000, .hard_max_ms = HARD_MAX_MS};
}

details_t details_get(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    details_t d = s_det;
    xSemaphoreGive(s_lock);
    return d;
}
cJSON *details_to_json(const details_t *d)
{
    cJSON *j = cJSON_CreateObject();
    cJSON_AddStringToObject(j, "name", d->name);
    cJSON_AddStringToObject(j, "motor", d->motor);
    cJSON_AddStringToObject(j, "notes", d->notes);
    cJSON_AddNumberToObject(j, "propellant_g", round(d->propellant_g * 100) / 100);
    cJSON_AddNumberToObject(j, "expected_n", round(d->expected_n * 10) / 10);
    return j;
}
void details_from_json(details_t *d, const cJSON *j)
{
    get_str(j, "name", d->name, sizeof(d->name));
    get_str(j, "motor", d->motor, sizeof(d->motor));
    get_str(j, "notes", d->notes, sizeof(d->notes));
    const cJSON *p = cJSON_GetObjectItemCaseSensitive(j, "propellant_g"), *e = cJSON_GetObjectItemCaseSensitive(j, "expected_n");
    if (cJSON_IsNumber(p) && p->valuedouble >= 0 && p->valuedouble < 1e6) d->propellant_g = p->valuedouble;
    if (cJSON_IsNumber(e) && e->valuedouble >= 0 && e->valuedouble < 1e6) d->expected_n = e->valuedouble;
}
void details_set(const details_t *d)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_det = *d;
    xSemaphoreGive(s_lock);
    cJSON *j = details_to_json(d);
    char *t = cJSON_Print(j);
    if (t) write_file(F_NEXT, t);
    cJSON_Delete(j);
    free(t);
}

void cal_history_add(const cJSON *entry)
{
    char *t = cJSON_PrintUnformatted(entry);
    FILE *f = t ? fopen(F_CAL, "a") : NULL;
    if (f) { fprintf(f, "%s\n", t); fclose(f); }
    free(t);
}
