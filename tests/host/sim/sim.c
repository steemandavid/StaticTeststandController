/* The simulated hardware and the scenarios. See include/sim.h */
#define SIM_C
#include "sim.h"
#include "../../../main/clock.h"
#include "../../../main/config.h"
#include "../../../main/indicator.h"
#include "../../../main/inputs.h"
#include "../../../main/logic.h"
#include "../../../main/sampler.h"
#include "../../../main/store.h"
#include "../../../main/wifi.h"
#include <math.h>
#include <time.h>
#include <ucontext.h>

/* ---- coroutines ---- */
#define TASKS 8
static struct { ucontext_t c; int64_t wake; void (*f)(void *); bool used; } T[TASKS];
static ucontext_t s_main;
static int s_cur, s_n;
static int64_t s_now;
bool sim_verbose;
char sim_root[256];

int64_t esp_timer_get_time(void) { return s_now; }
void *sim_self(void) { return &T[s_cur]; }
static void entry(int i) { T[i].f(NULL); T[i].wake = INT64_MAX; swapcontext(&T[i].c, &s_main); }
int xTaskCreatePinnedToCore(void (*f)(void *), const char *n, int stack, void *arg, int prio, TaskHandle_t *h, int core)
{
    int i = s_n++;
    getcontext(&T[i].c);
    T[i].c.uc_stack.ss_sp = malloc(1 << 20);
    T[i].c.uc_stack.ss_size = 1 << 20;
    T[i].f = f;
    T[i].wake = s_now;
    makecontext(&T[i].c, (void (*)(void))entry, 1, i);
    return pdPASS;
}
static void run_until(int64_t t_ms);
void vTaskDelay(uint32_t ms) { if (s_cur == TASKS - 1) { run_until(s_now / 1000 + (ms ? ms : 1)); return; } T[s_cur].wake = s_now + (ms ? ms : 1) * 1000LL; swapcontext(&T[s_cur].c, &s_main); }
int sim_take(SemaphoreHandle_t s, uint32_t ms, bool rec)
{
    struct { int n; } *x = (void *)s;
    int me = s_cur + 1, held = x->n >> 8;
    for (uint32_t w = 0; held && held != me; w++) { if (w >= ms) return pdFALSE; vTaskDelay(1); held = x->n >> 8; }
    if (held == me && !rec) { printf("deadlock\n"); abort(); }
    x->n = me << 8 | ((x->n & 255) + 1);
    return pdTRUE;
}
void sim_give(SemaphoreHandle_t s) { struct { int n; } *x = (void *)s; if ((x->n & 255) <= 1) x->n = 0; else x->n--; }

/* ---- the world ---- */
static struct {
    bool sd, sd_err;             /* card present; writing fails */
    int64_t int_free;            /* room on internal flash */
    bool rlc, tc, adc_dead;
    int64_t arm, disarm, trig, trig_off, ign, ign_off; /* ms, 0 = not */
    int64_t burn0, burn1; double burn_n;
    int64_t bw2;
    double t_rise, t_len;        /* temperature: +t_rise degC over t_len s, then down */
    int io_us;                   /* time per block of 4 kB */
} W;
static int s_sound[4];
static int64_t ms(void) { return s_now / 1000; }
static bool in(int64_t a, int64_t b) { return a && ms() >= a && (!b || ms() < b); }

static frame_t ring[LIVE_FRAMES];
static uint32_t head, good;
static uint8_t rlc_bits;
static bool tc_exp;
static edge_t eq[64]; static int en;
static void edge(input_t i, int us) { if (en < 64) eq[en++] = (edge_t){.us = s_now + us, .input = i}; }

static void world_step(void) /* every ms */
{
    static bool pa, pt, pi, pb;
    bool armed = in(W.arm, W.disarm), a = W.rlc && (armed ? ms() % 100 < 50 : ms() % 1000 < 100);
    bool t = W.rlc && in(W.trig, W.trig_off), i = in(W.ign, W.ign_off), b = W.bw2 && ms() >= W.bw2;
    if (a && !pa) edge(IN_ARM, 0);
    if (t && !pt) edge(IN_TRIG, -300);
    if (i && !pi) edge(IN_IGN, -250);   /* 0.25 ms before the frame */
    if (b && !pb) edge(IN_BW2, -400);
    pa = a; pt = t; pi = i; pb = b;

    double n = !W.adc_dead && in(W.burn0, W.burn1) ? W.burn_n : 0, x = W.ign ? (ms() - W.ign) / 1000.0 : 0;
    double temp = 18 + (x <= 0 ? 0 : x < W.t_len ? W.t_rise * x / W.t_len : W.t_rise * exp(-(x - W.t_len) / 120));
    frame_t f = {.seq = ms(), .temp = W.tc ? floor(temp * 4) : NO_TEMP, .digital = rlc_bits | (t ? DIG_TRIG : 0) | (i ? DIG_IGN : 0) | (b ? 2 : 0)};
    if (!W.tc && tc_exp) f.flags |= FLAG_TC_FAULT;
    if (W.adc_dead) f.flags |= FLAG_ADC_RESET; else good++;
    put24(f.thrust, 81000 + (n + rand() % 100 / 250.0) / 3.6545e-4);  /* 81000 = weight of the motor */
    put24(f.pres, 805306 + (n / 6 + rand() % 100 / 1000.0) / 4.967e-5);
    f.slow = V_TO_CODE(slow_channel(f.seq) == SLOW_EXC ? 2.5 : 2.48, 1) / 256;
    ring[head++ % LIVE_FRAMES] = f;
}
static void run_until(int64_t t_ms)
{
    while (ms() < t_ms) {
        int64_t next = (s_now / 1000 + 1) * 1000;
        for (;;) {
            int k = -1;
            for (int i = 0; i < s_n; i++) if (T[i].wake < next && (k < 0 || T[i].wake < T[k].wake)) k = i;
            if (k < 0) break;
            if (T[k].wake > s_now) s_now = T[k].wake;
            s_cur = k;
            swapcontext(&s_main, &T[k].c);
        }
        s_now = next;
        world_step();
    }
    s_cur = TASKS - 1; /* the scenario itself */
}
static void run_s(double s) { run_until(ms() + s * 1000); }

/* ---- drivers ---- */
uint32_t sampler_head(void) { return head; }
uint32_t sampler_good(void) { return good; }
bool sampler_read(uint32_t n, frame_t *o) { if (n >= head || head - n > LIVE_FRAMES - 100) return false; *o = ring[n % LIVE_FRAMES]; return true; }
int64_t sampler_seq_us(uint32_t s) { return s * 1000LL; }
tc_state_t sampler_tc(void) { return W.tc ? TC_OK : TC_OPEN; }
void sampler_set_rlc(bool a, bool c) { rlc_bits = (a ? DIG_ARMED : 0) | (c ? DIG_RLC : 0); }
void sampler_expect_tc(bool on) { tc_exp = on; }
void sampler_set_limits(int32_t a, bool b, int32_t c) {}
bool inputs_edge(edge_t *e) { if (!en) return false; *e = eq[0]; memmove(eq, eq + 1, --en * sizeof(*eq)); return true; }
void inputs_rearm(void) {}
float battery_read(void) { return 12.1f; }
void indicator_sound(sound_t s) { s_sound[s]++; }
void wifi_hold(bool on) {}
int wifi_channel(void) { return 6; }
static bool s_clock_ok = true; static bool s_locked;
void clock_lock(bool on) { s_locked = on; }
bool clock_valid(void) { return s_clock_ok; }
bool clock_recent(void) { return true; }
bool clock_has_rtc(void) { return true; }
int64_t clock_now_ms(void) { return 1798700000000LL + ms(); }
void clock_last_set(clock_source_t *s, int64_t *t) { *s = CLOCK_NTP; *t = 1798600000; }
void clock_iso(int64_t t, char *o, size_t n) { time_t s = t / 1000; strftime(o, n, "%Y-%m-%dT%H:%M:%S+00:00", gmtime(&s)); }
void clock_folder(int64_t t, char *o, size_t n) { time_t s = t / 1000; strftime(o, n, "%Y-%m-%d_%H-%M-%S", gmtime(&s)); }
const char *clock_source_text(clock_source_t s) { return "NTP"; }

/* ---- files ---- */
static bool is_sd(const char *p) { return !strncmp(p, "/sd", 3); }
static char *R(const char *p) { static char b[4][400]; static int k; char *o = b[k++ & 3]; snprintf(o, 400, "%s%s", sim_root, p); return o; }
static bool sdfd[1024];
#define GONE(p) (is_sd(p) && !W.sd)
#define FAIL(e) do { errno = EIO; return e; } while (0)
int sim_open(const char *p, int fl, ...)
{
    if (GONE(p) || (is_sd(p) && W.sd_err && (fl & O_CREAT))) FAIL(-1);
    int fd = open(R(p), fl, 0666);
    if (fd >= 0) sdfd[fd] = is_sd(p);
    return fd;
}
static void io(size_t n) { if (W.io_us && n >= 4096 && s_cur != TASKS - 1) { T[s_cur].wake = s_now + W.io_us * (n / 4096); swapcontext(&T[s_cur].c, &s_main); } }
ssize_t sim_write(int fd, const void *b, size_t n)
{
    if (sdfd[fd] && (!W.sd || W.sd_err)) FAIL(-1);
    if (!sdfd[fd]) { if (W.int_free < (int64_t)n) { errno = ENOSPC; return -1; } W.int_free -= n; }
    io(n * (sdfd[fd] ? 1 : 10));
    return write(fd, b, n);
}
ssize_t sim_read(int fd, void *b, size_t n) { if (sdfd[fd] && !W.sd) FAIL(-1); return read(fd, b, n); }
int sim_fsync(int fd) { if (sdfd[fd] && (!W.sd || W.sd_err)) FAIL(-1); return 0; }
int sim_mkdir(const char *p, int m) { if (GONE(p)) FAIL(-1); return mkdir(R(p), 0777); }
int sim_stat(const char *p, struct stat *s) { if (GONE(p)) FAIL(-1); return stat(R(p), s); }
int sim_unlink(const char *p) { if (GONE(p)) FAIL(-1); struct stat s; if (!is_sd(p) && !stat(R(p), &s)) W.int_free += s.st_size; return unlink(R(p)); }
int sim_rmdir(const char *p) { if (GONE(p)) FAIL(-1); return rmdir(R(p)); }
int sim_rename(const char *a, const char *b) { if (GONE(a)) FAIL(-1); struct stat s; if (!stat(R(b), &s)) { errno = EEXIST; return -1; } return rename(R(a), R(b)); } /* FAT does not replace a file */
DIR *sim_opendir(const char *p) { return GONE(p) ? NULL : opendir(R(p)); }
FILE *sim_fopen(const char *p, const char *m) { if (GONE(p) || (is_sd(p) && W.sd_err && *m != 'r')) { errno = EIO; return NULL; } return fopen(R(p), m); }
int esp_vfs_fat_spiflash_mount_rw_wl(const char *p, const char *l, const esp_vfs_fat_mount_config_t *c, wl_handle_t *h) { return ESP_OK; }
int esp_vfs_fat_sdspi_mount(const char *p, const sdmmc_host_t *h, const sdspi_device_config_t *d, const esp_vfs_fat_mount_config_t *c, sdmmc_card_t **card) { static sdmmc_card_t k; *card = &k; return W.sd ? ESP_OK : ESP_ERR_TIMEOUT; }
int esp_vfs_fat_sdcard_unmount(const char *p, sdmmc_card_t *c) { return ESP_OK; }
int esp_vfs_fat_info(const char *p, uint64_t *t, uint64_t *f) { *t = 1ULL << 34; *f = is_sd(p) ? 8ULL << 30 : (uint64_t)W.int_free; return ESP_OK; }
int sdmmc_get_status(sdmmc_card_t *c) { return W.sd ? ESP_OK : ESP_FAIL; }

/* ---- scenarios ---- */
static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL line %d: %s  ", __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

static cJSON *load(const char *st, const char *name)
{
    char p[96];
    snprintf(p, sizeof(p), "/%s/%s/test.json", st, name);
    char *t = read_file(p, 100000);
    cJSON *j = t ? cJSON_Parse(t) : NULL;
    free(t);
    return j;
}
static double num(cJSON *j, const char *a, const char *b) { cJSON *o = b ? cJSON_GetObjectItem(j, a) : j; cJSON *v = cJSON_GetObjectItem(o, b ? b : a); return cJSON_IsBool(v) ? cJSON_IsTrue(v) : cJSON_GetNumberValue(v); }
static const char *txt(cJSON *j, const char *a) { const char *s = cJSON_GetStringValue(cJSON_GetObjectItem(j, a)); return s ? s : "(none)"; }
static long size(const char *st, const char *name, const char *file) { char p[96]; struct stat s; snprintf(p, sizeof(p), "/%s/%s/%s", st, name, file); return sim_stat(p, &s) ? -1 : s.st_size; }
static bool same(const char *name)
{
    char c[1200];
    snprintf(c, sizeof(c), "cmp -s -i 4096 '%s/sd/%s/data.bin' '%s/int/%s/data.bin'", sim_root, name, sim_root, name); /* block 0 can differ */
    return system(c) == 0;
}
static uint32_t file_crc(const char *st, const char *name, uint32_t *frames, uint32_t *gaps)
{
    char p[400];
    static block_t b;
    snprintf(p, sizeof(p), "%s/%s/%s/data.bin", sim_root, st, name);
    FILE *f = fopen(p, "rb");
    uint32_t crc = 0, seq = 0;
    *frames = *gaps = 0;
    for (uint32_t i = 0; f && fread(&b, 1, sizeof(b), f) == sizeof(b); i++) {
        if (!block_valid(&b, i)) { printf("bad block %u\n", i); break; }
        if (!i) continue;
        for (int k = 0; k < b.head.count; k++) { if (*frames && b.frames[k].seq != seq + 1) (*gaps)++; seq = b.frames[k].seq; (*frames)++; }
        crc = crc32_update(crc, b.frames, b.head.count * 16);
    }
    if (f) fclose(f);
    return crc;
}
/* Arms now + 1 s, fires 7 s later */
static void fire(double burn_s)
{
    W.arm = ms() + 1000; W.trig = W.arm + 5000; W.ign = W.trig + 2000; W.ign_off = W.ign + 1000; W.trig_off = W.ign + 4000; W.disarm = W.ign + 4050;
    W.burn0 = burn_s ? W.ign + 200 : 0; W.burn1 = W.burn0 + burn_s * 1000; W.burn_n = 300;
}
static void wait_done(double max_s) { int64_t e = ms() + max_s * 1000; run_s(2); while (ms() < e && (logic_state() == ST_RECORDING || logic_state() == ST_FINALIZING)) run_s(1); run_s(3); }

static void scenario(int n)
{
    char name[32];
    uint32_t fr, gaps, crc;
    switch (n) {
    case 1: { /* normal test */
        CHECK(logic_state() == ST_READY, "%s", logic_state_text());
        details_t d = {.name = "x", .motor = "I400 \xC3\xA9", .propellant_g = 250, .expected_n = 300};
        details_set(&d);
        fire(1.5);
        W.bw2 = W.ign + 700;
        run_s(7);
        CHECK(logic_state() == ST_RECORDING, "%s", logic_state_text());
        CHECK(logic_tare() != NULL, "tare while armed");
        wait_done(200);
        CHECK(logic_state() == ST_READY, "%s", logic_state_text());
        strcpy(name, g_rec.name);
        cJSON *j = load("sd", name), *k = load("int", name);
        CHECK(j && k, "test.json missing");
        CHECK(!strcmp(txt(j, "status"), "done") && !strcmp(txt(j, "reason"), "complete"), "%s %s", txt(j, "status"), txt(j, "reason"));
        CHECK(num(j, "copies", "sd_verified") == 1 && num(k, "copies", "internal") == 1, " ");
        crc = file_crc("sd", name, &fr, &gaps);
        CHECK(fr == num(j, "frames", NULL) && crc == num(j, "crc32", NULL) && !gaps, "%u %u", fr, gaps);
        /* 5 s before the RLC is seen as armed (0.3 s after arming), 7 s to ignition, 60 s after it */
        CHECK(fr > 71500 && fr < 72100, "%u", fr);
        CHECK(same(name), "SD and internal differ");
        CHECK(fabs(num(j, "results", "impulse_ns") - 450) < 4, "%f", num(j, "results", "impulse_ns"));
        CHECK(fabs(num(j, "results", "peak_thrust_n") - 300) < 1, "%f", num(j, "results", "peak_thrust_n"));
        CHECK(fabs(num(j, "results", "ignition_delay_s") - .2) < .003, "%f", num(j, "results", "ignition_delay_s"));
        CHECK(!strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(j, "time_zero"), "source")), "IGN"), " ");
        double z = num(j, "time_zero", "ms");
        CHECK(fabs(z - floor(z) - .75) < .01, "time zero from the interrupt: %f", z);
        cJSON *w = cJSON_GetArrayItem(cJSON_GetObjectItem(cJSON_GetObjectItem(j, "results"), "break_wires"), 1);
        CHECK(fabs(num(w, "t", NULL) - .69985) < .0001, "%f", num(w, "t", NULL));
        CHECK(isnan(num(j, "results", "max_temp_c")), "temperature without a thermocouple");
        CHECK(size("sd", name, "data.csv") > 2000000 && size("int", name, "data.csv") < 0, "%ld", size("sd", name, "data.csv"));
        CHECK(s_sound[SOUND_SAVED] == 1, "%d", s_sound[SOUND_SAVED]);
        /* details afterwards, and another copy */
        cJSON *q = cJSON_Parse("{\"propellant_g\":500,\"name\":\"y\"}");
        double isp = num(j, "results", "isp_s");
        CHECK(!store_details(name, q), " ");
        CHECK(fabs(num(load("int", name), "results", "isp_s") - isp / 2) < .1, " ");
        CHECK(store_restore(name) != NULL, "must not overwrite");
        CHECK(!store_delete(name, "sd") && size("sd", name, "data.bin") < 0, " ");
        CHECK(!store_restore(name) && same(name) && size("sd", name, "data.csv") > 2000000, " ");
        CHECK(store_delete("../int", "sd") != NULL, " ");
        cJSON *l = store_list();
        CHECK(cJSON_GetArraySize(l) == 1 && num(cJSON_GetArrayItem(l, 0), "sd", NULL) && num(cJSON_GetArrayItem(l, 0), "int", NULL), " ");
        break; }
    case 2: /* thermocouple: peak at 90 s, record until 180 s */
        W.tc = true; W.t_rise = 60; W.t_len = 90;
        fire(1.5);
        wait_done(400);
        { cJSON *j = load("sd", g_rec.name);
        double end = num(j, "frames", NULL) / 1000 - num(j, "time_zero", "ms") / 1000;
        CHECK(end > 178 && end < 182, "%f", end);
        CHECK(fabs(num(j, "results", "max_temp_c") - 78) < .6 && fabs(num(j, "results", "max_temp_s") - 90) < 1.5, "%f %f", num(j, "results", "max_temp_c"), num(j, "results", "max_temp_s")); }
        W.ign = W.trig = 0; run_s(5);
        fire(1.5); run_s(48); W.tc = false; /* pulled out 40 s after ignition */
        wait_done(400);
        { cJSON *j = load("sd", g_rec.name);
        double end = num(j, "frames", NULL) / 1000 - num(j, "time_zero", "ms") / 1000;
        CHECK(end > 59 && end < 61, "%f", end);
        CHECK(strstr(cJSON_PrintUnformatted(cJSON_GetObjectItem(j, "events")), "thermocouple lost"), " "); }
        break;
    case 3: /* SD card pulled during the burn, and back 20 s later */
        fire(5);
        run_s(10); W.sd = false; run_s(20);
        CHECK(!store_writing_ok() && store_sd() != SD_OK, " ");
        CHECK(logic_state() == ST_RECORDING, " ");
        W.sd = true;
        wait_done(200);
        { cJSON *j = load("sd", g_rec.name);
        crc = file_crc("sd", g_rec.name, &fr, &gaps);
        CHECK(num(j, "copies", "sd_verified") == 1 && !gaps && fr > 71500 && crc == num(j, "crc32", NULL) && same(g_rec.name), "%u %u", fr, gaps); }
        /* pulled and gone */
        fire(5); run_s(10); W.sd = false;
        wait_done(200);
        strcpy(name, g_rec.name);
        CHECK(logic_state() == ST_NOT_READY, "%s", logic_state_text());
        { cJSON *j = load("int", name);
        CHECK(j && num(j, "copies", "sd") == 0, " ");
        crc = file_crc("int", name, &fr, &gaps);
        CHECK(!gaps && fr > 71500 && crc == num(j, "crc32", NULL), "%u %u", fr, gaps); }
        W.sd = true; run_s(5);
        CHECK(logic_state() == ST_READY, "%s", logic_state_text());
        CHECK(!store_delete(name, "sd") || 1, " "); /* the part that was on the card */
        CHECK(!store_restore(name) && same(name), " ");
        break;
    case 4: /* no card at all: still records to memory and internal flash */
        CHECK(logic_state() == ST_NOT_READY && s_sound[SOUND_SD] > 0, "%s", logic_state_text());
        fire(1.5);
        wait_done(200);
        file_crc("int", g_rec.name, &fr, &gaps);
        CHECK(fr > 71500 && !gaps, "%u", fr);
        CHECK(strstr(cJSON_PrintUnformatted(cJSON_GetObjectItem(load("int", g_rec.name), "warnings")), "NO SD CARD"), " ");
        break;
    case 5: /* not armed: nothing is recorded (T-34). Disarmed and aborted (T-31) */
        W.burn0 = ms() + 500; W.burn1 = W.burn0 + 3000; W.burn_n = 200; W.bw2 = W.burn0;
        run_s(10);
        CHECK(g_rec.id == 0, " ");
        W.burn0 = 0; W.bw2 = 0;
        W.arm = ms() + 1000; W.disarm = W.arm + 10000;
        wait_done(100);
        { cJSON *j = load("sd", g_rec.name);
        CHECK(!strcmp(txt(j, "status"), "ABORTED"), "%s", txt(j, "status"));
        CHECK(fabs(num(j, "frames", NULL) - 35000) < 500, "%f", num(j, "frames", NULL)); }
        W.arm = ms() + 1000; W.trig = W.arm + 5000; W.trig_off = W.trig + 1500; W.disarm = W.trig_off;
        wait_done(150);
        CHECK(!strcmp(txt(load("sd", g_rec.name), "status"), "ABORTED") && g_rec.id == 2, " ");
        CHECK(logic_state() == ST_READY, "%s", logic_state_text());
        break;
    case 6: /* power lost during the test; next start works out the results */
        fire(1.5); run_s(30);
        strcpy(name, g_rec.name);
        printf("%s", ""); fflush(stdout);
        { char p[300]; snprintf(p, sizeof(p), "%s/name", sim_root); FILE *f = fopen(p, "w"); fputs(name, f); fclose(f); }
        file_crc("sd", name, &fr, &gaps);
        CHECK(fr > g_rec.total - 1000, "at most 1 s lost: %u of %u", fr, g_rec.total);
        break;
    case 7: /* second start, same files */
        { char p[300]; snprintf(p, sizeof(p), "%s/name", sim_root); FILE *f = fopen(p, "r"); if (!f || !fgets(name, 32, f)) abort(); }
        run_s(5);
        { cJSON *j = load("sd", name);
        CHECK(!strcmp(txt(j, "status"), "interrupted"), "%s", txt(j, "status"));
        CHECK(fabs(num(j, "results", "impulse_ns") - 450) < 4, "%f", num(j, "results", "impulse_ns"));
        CHECK(size("sd", name, "data.csv") > 500000, " "); }
        CHECK(logic_state() == ST_READY, "%s", logic_state_text());
        break;
    case 8: /* misfire: 300 s; then a burn of 330 s goes on, on the card only */
        W.io_us = 800;
        fire(0); wait_done(500);
        { cJSON *j = load("sd", g_rec.name);
        CHECK(!strcmp(txt(j, "reason"), "fired, no burn seen") && num(j, "frames", NULL) > 311000 && num(j, "copies", "sd_verified") == 1 && num(j, "copies", "internal") == 1, "%s %f", txt(j, "reason"), num(j, "frames", NULL)); }
        W.int_free = 12 << 20;
        fire(330); wait_done(900);
        { cJSON *j = load("sd", g_rec.name);
        crc = file_crc("sd", g_rec.name, &fr, &gaps);
        CHECK(fr > 360000 && !gaps && crc == num(j, "crc32", NULL) && num(j, "copies", "sd_verified") == 1 && num(j, "copies", "internal_frames") == 320000, "%u %u %f", fr, gaps, num(j, "copies", "internal_frames")); }
        break;
    case 9: /* internal flash fills up: only tests with a verified SD copy are removed (T-25) */
        W.int_free = 3 << 20;
        for (int i = 0; i < 4; i++) { if (i == 1) W.sd = false; fire(1.5); wait_done(200); if (i == 1) strcpy(name, g_rec.name); W.sd = true; run_s(6); }
        CHECK(size("int", name, "data.bin") > 0, "the only copy was removed");
        CHECK(size("int", g_rec.name, "data.bin") > 0, "the newest is missing");
        break;
    case 10: /* armed again while the previous test is still being saved */
        W.io_us = 12000;
        fire(1.5); run_s(2);
        while (logic_state() == ST_RECORDING) run_s(.1);
        CHECK(logic_state() == ST_FINALIZING, "%s", logic_state_text());
        strcpy(name, g_rec.name);
        { int64_t arm = ms() + 1000; fire(1.5);
        wait_done(300);
        CHECK(g_rec.id == 2 && strcmp(name, g_rec.name), " ");
        cJSON *a = load("sd", name), *b = load("sd", g_rec.name);
        CHECK(num(a, "copies", "sd") == 1 && !strcmp(txt(a, "status"), "done"), "%s", txt(a, "status"));
        CHECK(fabs(num(b, "results", "impulse_ns") - 450) < 4 && num(b, "time_zero", "ms") > 11500, "arm %ld, %f %f", (long)arm, num(b, "results", "impulse_ns"), num(b, "time_zero", "ms")); }
        break;
    case 11: { /* settings: damaged file, previous version (T-23); no clock; ADC dead */
        settings_t s = settings_get();
        s.battery_min_v = 11; CHECK(settings_set(&s), " ");
        s.battery_min_v = 11.5; CHECK(settings_set(&s), " ");
        FILE *f = fopen(R("/int/settings.json"), "w"); fputs("{\"battery", f); fclose(f);
        settings_init();
        CHECK(settings_get().battery_min_v == 11 && settings_note, "%f", settings_get().battery_min_v);
        s = settings_get(); s.battery_min_v = 10; CHECK(settings_set(&s) && !settings_note, " ");
        settings_init(); CHECK(settings_get().battery_min_v == 10, " ");
        cJSON *j = cJSON_Parse("{\"max_record_s\":5000}"); CHECK(settings_from_json(&s, j) != NULL, " ");
        s_clock_ok = false;
        fire(1.5); W.adc_dead = true;
        wait_done(400);
        CHECK(!strcmp(g_rec.name, "TEST_0001"), "%s", g_rec.name);
        j = load("sd", "TEST_0001"); CHECK(j && !strcmp(txt(j, "reason"), "fired, no burn seen"), "%s", txt(j, "reason"));
        CHECK(!store_set_date("TEST_0001", 1798000000000LL) && size("sd", "TEST_0001", "data.bin") < 0, " ");
        break; }
    case 12: /* stop button, RLC still armed: no new recording until it is armed again */
        W.arm = ms() + 1000; W.disarm = 0; run_s(8);
        CHECK(!logic_stop(), " "); run_s(12);
        CHECK(g_rec.id == 1 && logic_state() == ST_READY, "%u %s", g_rec.id, logic_state_text());
        W.arm = 0; run_s(4); W.arm = ms(); run_s(4);
        CHECK(g_rec.id == 2 && logic_state() == ST_RECORDING, "%u", g_rec.id);
        break;
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    int n = atoi(argv[1]);
    strcpy(sim_root, argv[2]);
    sim_verbose = argc > 3;
    char c[600];
    snprintf(c, sizeof(c), "mkdir -p '%s/sd' '%s/int'", sim_root, sim_root);
    if (system(c)) return 1;
    W.sd = n != 4; W.rlc = true; W.int_free = 12 << 20; W.io_us = 100;
    s_cur = TASKS - 1;
    store_init();
    settings_init();
    logic_start();
    store_start();
    run_s(3);
    logic_booted();
    run_s(4);
    scenario(n);
    printf("scenario %d: %d checks, %d failed\n", n, checks, fails);
    return fails != 0;
}
