#include "logic.h"
#include "clock.h"
#include "config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "indicator.h"
#include "inputs.h"
#include "sampler.h"
#include "store.h"
#include "wifi.h"
#include "core/rlc_decoder.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *TAG = "logic";
record_t g_rec;
static frame_t *s_buf;

static _Atomic int s_state = ST_BOOT;
static _Atomic int s_rlc = RLC_NONE;
static _Atomic bool s_booted, s_warn, s_stop, s_new_settings = true;
static _Atomic bool s_calib;
static _Atomic int64_t s_beat;
static _Atomic uint32_t s_next; /* recording: next sampler frame to take */
static bool s_wait_disarm, s_pending;
static uint32_t s_pending_first;

/* ---- checks ---- */
typedef enum { OK, WARN, FAIL } level_t;
typedef enum { CK_ADC, CK_CELL, CK_EXC, CK_SD, CK_BAT, CK_RLC, CK_LOOP, CK_CAL, CK_INT, CK_CLOCK, CK_BW, CK_LOAD, CK_SPAN, CK_TEMP, CK_SET, CK_WIFI, CK_COUNT } check_id_t;
static const char *const CHECK_NAME[CK_COUNT] = {"ADC", "Load cell", "Excitation", "SD card", "Battery", "RLC", "Pressure loop",
    "Calibration", "Second copy", "Clock", "Break wires", "Expected load", "Load cell check", "Thermocouple", "Settings", "Wi-Fi"};
typedef struct { level_t level; char text[72]; } check_t;
static check_t s_check[CK_COUNT];
static SemaphoreHandle_t s_lock; /* checks, s_sec, live */
static bool s_required_ok;

static void set(check_t *c, level_t l, const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    c->level = l;
    vsnprintf(c->text, sizeof(c->text), fmt, a);
    va_end(a);
}

/* Averages over one second */
typedef struct {
    double t, t2, p, p2, exc, sp, sn;
    uint32_t n, nexc, nsp, nsn;
} acc_t;
static struct { double thrust_raw, thrust_sd, pressure_raw, pressure_sd; float exc, sp, sn; bool valid; } s_sec;
static acc_t s_acc;
static live_t s_live;
static double s_lt, s_lp; static uint32_t s_ln;
static float s_bat;

/* ---- edges ---- */
#define EDGES 64
static edge_t s_edge[EDGES];
static uint32_t s_edges;

static double exact_ms(input_t in, double ms) /* the interrupt time that belongs to an event seen in the frames */
{
    double best = 3.5, out = ms;
    int64_t base = sampler_seq_us(g_rec.first_seq);
    for (uint32_t i = s_edges > EDGES ? s_edges - EDGES : 0; i < s_edges; i++) {
        const edge_t *e = &s_edge[i % EDGES];
        double m = (e->us - base) / 1000.0;
        if (e->input == in && fabs(m - ms) < best) { best = fabs(m - ms); out = m; }
    }
    return out;
}

/* ---- recording ---- */
bool rec_read(uint32_t i, frame_t *out)
{
    if (i < atomic_load(&g_rec.count)) { *out = s_buf[i]; return true; }
    return i < atomic_load(&g_rec.total) && sampler_read(g_rec.first + i, out);
}

static double over_load(const settings_t *s, double raw) { return (raw - s->thrust_cal_zero) * s->cal.thrust_scale; }

static void rec_start(uint32_t first)
{
    record_t *r = &g_rec;
    uint32_t id = r->id + 1, head = sampler_head();
    if (head - first > LIVE_FRAMES - 1000) first = head - (LIVE_FRAMES - 1000);
    memset(r, 0, sizeof(*r));
    r->id = id;
    r->first = first;
    r->set = settings_get();
    r->det = details_get();
    r->cal = r->set.cal;

    /* Baseline: before arming the motor is on the stand and nothing happens */
    double t = 0, p = 0;
    uint32_t n = 0;
    frame_t f;
    for (uint32_t i = first; i < first + PRE_FRAMES && i < head; i++) {
        if (!sampler_read(i, &f)) continue;
        if (i == first) r->first_seq = f.seq;
        if (f.digital & DIG_ARMED) break;
        if (f.flags & FLAG_ADC_RESET) continue;
        t += get24(f.thrust);
        p += get24(f.pres);
        n++;
    }
    r->thrust_base = n ? t / n : r->cal.thrust_zero;
    r->pressure_base = n ? p / n : r->cal.pressure_zero;
    r->cal.thrust_zero = r->thrust_base;

    clock_source_t src;
    clock_last_set(&src, &r->clock_set);
    r->clock_src = src;
    r->clock_ok = clock_valid();
    r->start_ms = clock_now_ms() - (esp_timer_get_time() - sampler_seq_us(r->first_seq)) / 1000;
    r->tc = sampler_tc() == TC_OK;
    sampler_expect_tc(r->tc);
    r->bat_v = r->bat_min = s_bat;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    r->exc_v = s_sec.exc;
    for (int i = 0; i < CK_COUNT; i++)
        if (s_check[i].level != OK && r->n_warnings < 8) snprintf(r->warnings[r->n_warnings++], 72, "%.20s: %.48s", CHECK_NAME[i], s_check[i].text);
    xSemaphoreGive(s_lock);

    tracker_cfg_t tc = settings_tracker(&r->set);
    sampler_read(first, &f);
    tracker_init(&r->tr, &tc, r->tc, f.digital & DIG_BW_MASK);
    atomic_store(&s_next, first);
    atomic_store(&s_stop, false);
    atomic_store(&r->active, true);
    atomic_store(&s_state, ST_RECORDING);
    ESP_LOGI(TAG, "recording %lu, thermocouple %s", (unsigned long)id, r->tc ? "yes" : "no");
}

static void rec_end(end_reason_t why)
{
    record_t *r = &g_rec;
    r->why = why;
    r->t0_ms = r->tr.t0_source == T0_IGN ? exact_ms(IN_IGN, r->tr.t0)
             : r->tr.t0_source == T0_TRIG ? exact_ms(IN_TRIG, r->tr.t0 - 2000.0) + 2000
             : r->tr.t0_source == T0_EVENT ? r->tr.t0 : PRE_FRAMES; /* no event at all: the moment of arming */
    for (int i = 0; i < 4; i++) r->bw_ms[i] = r->tr.bw_broke[i] ? exact_ms(IN_BW1 + i, r->tr.bw_first[i]) : NAN;
    sampler_expect_tc(false);
    s_wait_disarm = true;
    atomic_store(&s_state, ST_FINALIZING);
    atomic_store(&r->ended, true); /* from here on the store task has it */
    ESP_LOGI(TAG, "end: %s, %lu frames", end_reason_text(why), (unsigned long)r->total);
}

static void rec_run(void)
{
    record_t *r = &g_rec;
    uint32_t head = sampler_head(), next = atomic_load(&s_next);
    if (s_bat < r->bat_min) r->bat_min = s_bat;
    for (; next != head; next++) {
        frame_t f;
        if (!sampler_read(next, &f)) continue; /* cannot happen: that is 32 s behind */
        /* IGN shorter than 3 ms is noise. Look ahead, so wait for the next frames first */
        bool ign = f.digital & DIG_IGN;
        if (ign && !r->tr.ign_seen) {
            if (head - next < 3) return;
            frame_t g;
            for (int k = 1; k < 3; k++) if (!sampler_read(next + k, &g) || !(g.digital & DIG_IGN)) ign = false;
        }
        uint32_t c = atomic_load(&r->count);
        if (c < REC_FRAMES && c == next - r->first) { s_buf[c] = f; atomic_store(&r->count, c + 1); }
        atomic_store(&r->total, next - r->first + 1);
        atomic_store(&s_next, next + 1);

        int32_t raw = get24(f.thrust);
        float load = over_load(&r->set, raw);
        if (load > r->peak_load_n && !(f.flags & FLAG_ADC_RESET)) r->peak_load_n = load;
        tracker_in_t in = {.ms = f.seq - r->first_seq, .thrust = (raw - r->thrust_base) * r->cal.thrust_scale,
            .pressure = (get24(f.pres) - r->pressure_base) * r->cal.pressure_scale, .temp = f.temp == NO_TEMP ? NAN : f.temp * 0.25f,
            .bw = f.digital & DIG_BW_MASK, .trig = f.digital & DIG_TRIG && f.digital & DIG_ARMED, .ign = ign,
            .armed = f.digital & DIG_ARMED, .connected = f.digital & DIG_RLC};
        end_reason_t e = tracker_step(&r->tr, &in);
        if (!e && atomic_load(&s_stop)) e = END_USER;
        if (!e && c >= REC_FRAMES && !store_writing_ok()) e = END_FULL;
        if (e) { rec_end(e); return; }
    }
}

/* ---- once per frame, for the page and the checks ---- */
static void live_run(void)
{
    static uint32_t next;
    static calib_t cal;
    uint32_t head = sampler_head();
    if (head - next > 2000) next = head - 2000;
    if (atomic_exchange(&s_new_settings, false)) {
        settings_t s = settings_get();
        double over = s.thrust_cal_zero + s.load_cell_rated_n / s.cal.thrust_scale;
        double lim = V_TO_CODE(0.020 * SHUNT_OHM, 1);
        over = fmax(-8388608, fmin(8388607, over));
        sampler_set_limits(over, s.cal.thrust_scale < 0, lim);
    }
    cal = settings_get().cal;
    if (atomic_load(&s_state) == ST_RECORDING) cal.thrust_zero = g_rec.thrust_base;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    for (; next != head; next++) {
        frame_t f;
        if (!sampler_read(next, &f)) continue;
        s_live.digital = f.digital;
        s_live.flags |= f.flags;
        s_live.temp = f.temp == NO_TEMP ? NAN : f.temp * 0.25f;
        if (f.flags & FLAG_ADC_RESET) continue;
        double rt = get24(f.thrust), rp = get24(f.pres), v = CODE_TO_V(f.slow * 256.0, 1);
        s_acc.t += rt; s_acc.t2 += rt * rt; s_acc.p += rp; s_acc.p2 += rp * rp; s_acc.n++;
        switch (slow_channel(f.seq)) {
        case SLOW_EXC: s_acc.exc += 2 * v; s_acc.nexc++; break;
        case SLOW_SP:  s_acc.sp += v; s_acc.nsp++; break;
        case SLOW_SN:  s_acc.sn += v; s_acc.nsn++; break;
        }
        float t = (rt - cal.thrust_zero) * cal.thrust_scale, p = (rp - cal.pressure_zero) * cal.pressure_scale;
        if (!s_ln || t < s_live.tmin) s_live.tmin = t;
        if (!s_ln || t > s_live.tmax) s_live.tmax = t;
        if (!s_ln || p < s_live.pmin) s_live.pmin = p;
        if (!s_ln || p > s_live.pmax) s_live.pmax = p;
        s_lt += t; s_lp += p; s_ln++;
        if (t > s_live.peak_t) s_live.peak_t = t;
        if (p > s_live.peak_p) s_live.peak_p = p;
    }
    xSemaphoreGive(s_lock);
}

void logic_live(live_t *l)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_ln) { s_live.t = s_lt / s_ln; s_live.p = s_lp / s_ln; }
    s_lt = s_lp = 0;
    s_ln = 0;
    *l = s_live;
    s_live.flags = 0;
    xSemaphoreGive(s_lock);
    l->rec_id = g_rec.id;
    l->rec_total = atomic_load(&g_rec.total);
    l->rel_s = NAN;
    l->have_t0 = false;
    if (atomic_load(&s_state) == ST_RECORDING) {
        l->have_t0 = g_rec.tr.t0_source != T0_NONE;
        l->rel_s = ((double)g_rec.tr.now - (l->have_t0 ? g_rec.tr.t0 : 0)) / 1000;
    }
}

static double sd(double sum, double sq, uint32_t n) { double v = sq / n - sum / n * (sum / n); return v > 0 ? sqrt(v) : 0; }

static void second_run(void)
{
    static uint32_t good;
    static int64_t at;
    static int bad;
    int64_t now = esp_timer_get_time();
    if (now - at < 1000000) return;
    uint32_t g = sampler_good();
    double rate = at ? (g - good) * 1e6 / (now - at) : 0;
    good = g;
    at = now;
    s_bat = battery_read();
    settings_t s = settings_get();
    details_t d = details_get();

    xSemaphoreTake(s_lock, portMAX_DELAY);
    acc_t a = s_acc;
    memset(&s_acc, 0, sizeof(s_acc));
    s_sec.valid = a.n > 500 && a.nexc && a.nsp && a.nsn;
    if (s_sec.valid) {
        s_sec.thrust_raw = a.t / a.n; s_sec.thrust_sd = sd(a.t, a.t2, a.n);
        s_sec.pressure_raw = a.p / a.n; s_sec.pressure_sd = sd(a.p, a.p2, a.n);
        s_sec.exc = a.exc / a.nexc; s_sec.sp = a.sp / a.nsp; s_sec.sn = a.sn / a.nsn;
    }
    check_t *c = s_check;
    bad = rate < 990 || rate > 1010 ? bad + 1 : 0; /* saving a setting stops sampling for a moment */
    if (!s_sec.valid && bad) set(&c[CK_ADC], FAIL, "No readings from the ADC");
    else if (bad >= 3) set(&c[CK_ADC], FAIL, "%.0f readings/s instead of 1000", rate);
    else if (s_sec.valid) set(&c[CK_ADC], OK, "1000 readings/s");
    if (!s_sec.valid) {
        set(&c[CK_CELL], FAIL, "Unknown without ADC");
        set(&c[CK_EXC], FAIL, "Unknown without ADC");
        set(&c[CK_LOOP], WARN, "Unknown without ADC");
    } else {
        /* A connected bridge holds both signal wires at half the excitation; a loose wire drifts away */
        float half = s_sec.exc / 2;
        bool p = fabsf(s_sec.sp - half) < 0.3f, n = fabsf(s_sec.sn - half) < 0.3f;
        if (p && n && fabs(s_sec.thrust_raw) < 8300000) set(&c[CK_CELL], OK, "Connected");
        else set(&c[CK_CELL], FAIL, "Not connected (S+ %.2f V, S- %.2f V)", s_sec.sp, s_sec.sn);
        set(&c[CK_EXC], fabsf(s_sec.exc - 5) <= 0.25f ? OK : FAIL, "%.2f V", s_sec.exc);
        float ma = CODE_TO_V(s_sec.pressure_raw, 1) / SHUNT_OHM * 1000;
        if (ma < 0.5f) set(&c[CK_LOOP], WARN, "%.1f mA: broken wire or no transducer", fabsf(ma));
        else set(&c[CK_LOOP], ma >= 3.6f && ma <= 4.5f ? OK : WARN, "%.2f mA%s", ma, ma > 4.5f ? ": pressure at rest?" : ma < 3.6f ? ": too low" : "");
    }
    sd_state_t sds = store_sd();
    set(&c[CK_SD], sds == SD_OK ? OK : FAIL, "%s", sds == SD_OK ? "Written and read back" : sds == SD_NONE ? "NO SD CARD" : sds == SD_FULL ? "SD CARD FULL" : "SD CARD FAULT");
    set(&c[CK_BAT], s_bat >= s.battery_min_v ? OK : FAIL, "%.1f V", s_bat);
    int rlc = atomic_load(&s_rlc);
    set(&c[CK_RLC], rlc == RLC_NONE ? FAIL : OK, "%s", rlc == RLC_NONE ? "No cable, or RLC base off" : rlc == RLC_ARMED ? "ARMED" : "Connected, not armed");
    if (s.thrust_state == CAL_DONE && s.pressure_state == CAL_DONE) set(&c[CK_CAL], OK, "Thrust and pressure calibrated");
    else set(&c[CK_CAL], WARN, "Thrust: %s, pressure: %s", s.thrust_state == CAL_DONE ? "calibrated" : "not calibrated",
             s.pressure_state == CAL_DONE ? "calibrated" : s.pressure_state == CAL_NOMINAL ? "nominal" : "not calibrated");
    if (!store_int_ok()) set(&c[CK_INT], WARN, "Internal flash does not work");
    else set(&c[CK_INT], store_int_room() ? OK : WARN, "%s", store_int_room() ? "Room for a full recording" : "Internal flash full: no second copy");
    if (!clock_has_rtc()) set(&c[CK_CLOCK], WARN, "Clock chip not found");
    else if (!clock_valid()) set(&c[CK_CLOCK], WARN, "Not set");
    else set(&c[CK_CLOCK], clock_recent() ? OK : WARN, "%s", clock_recent() ? "Set less than 30 days ago" : "Not checked for 30 days");
    uint8_t bw = s_live.digital & DIG_BW_MASK;
    if (bw) set(&c[CK_BW], WARN, "Open:%s%s%s%s", bw & 1 ? " 1" : "", bw & 2 ? " 2" : "", bw & 4 ? " 3" : "", bw & 8 ? " 4" : "");
    else set(&c[CK_BW], OK, "All 4 intact");
    double load = d.expected_n + fmax(0, (s.cal.thrust_zero - s.thrust_cal_zero) * s.cal.thrust_scale);
    if (d.expected_n <= 0) set(&c[CK_LOAD], WARN, "Expected peak thrust not entered");
    else if (load > s.load_cell_safe_n) set(&c[CK_LOAD], WARN, "%.0f N: ABOVE THE SAFE LIMIT of %.0f N", load, s.load_cell_safe_n);
    else set(&c[CK_LOAD], load > s.load_cell_rated_n ? WARN : OK, "%.0f N of %.0f N, motor included", load, s.load_cell_rated_n);
    set(&c[CK_SPAN], s.cell_check ? WARN : OK, "%s", s.cell_check ? "Overloaded in a test: calibrate with weights" : "No overload since calibration");
    static const char *const TC[] = {"None connected (optional)", "Connected", "SHORT CIRCUIT: use an insulated junction", "Converter does not answer"};
    tc_state_t tcs = sampler_tc();
    set(&c[CK_TEMP], tcs >= TC_SHORT ? WARN : OK, "%s", TC[tcs]);
    set(&c[CK_SET], settings_note ? WARN : OK, "%s", settings_note ? settings_note : "Loaded");
    int ch = wifi_channel();
    set(&c[CK_WIFI], rlc != RLC_NONE && ch != 6 ? WARN : OK, ch == 6 ? "Channel 6" : "Channel %d: may disturb the RLC or camera", ch);

    s_required_ok = true;
    bool w = false;
    for (int i = 0; i < CK_COUNT; i++) {
        if (c[i].level == FAIL) s_required_ok = false;
        if (c[i].level == WARN) w = true;
    }
    atomic_store(&s_warn, w);
    xSemaphoreGive(s_lock);
    if (atomic_load(&s_state) != ST_RECORDING) inputs_rearm();
}

static void sounds(state_t st)
{
    static bool was_ready;
    static int64_t next;
    int64_t now = esp_timer_get_time();
    if (st == ST_READY) {
        if (!was_ready) indicator_sound(SOUND_READY);
        was_ready = true;
        next = now;
    } else if (st == ST_NOT_READY && now >= next && atomic_load(&s_booted)) {
        next = now + 3000000;
        if (store_sd() != SD_OK) indicator_sound(SOUND_SD);
        else if (was_ready) indicator_sound(SOUND_LOST);
    }
    if (st == ST_FINALIZING || st == ST_CALIBRATE) was_ready = false;
}

static void task(void *arg)
{
    rlc_decoder_t dec = {0};
    esp_task_wdt_add(NULL);
    TickType_t wake = xTaskGetTickCount();
    for (;;) {
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(10));
        if (xTaskGetTickCount() - wake > pdMS_TO_TICKS(100)) wake = xTaskGetTickCount();
        esp_task_wdt_reset();
        atomic_store(&s_beat, esp_timer_get_time());

        edge_t e;
        while (inputs_edge(&e)) {
            if (e.input == IN_ARM) rlc_rise(&dec, e.us);
            else s_edge[s_edges++ % EDGES] = e;
        }
        rlc_state_t rlc = rlc_poll(&dec, esp_timer_get_time());
        bool armed = rlc == RLC_ARMED, was = atomic_load(&s_rlc) == RLC_ARMED;
        atomic_store(&s_rlc, rlc);
        sampler_set_rlc(armed, rlc != RLC_NONE);
        if (!armed) s_wait_disarm = false;
        wifi_hold(armed || atomic_load(&s_state) == ST_RECORDING);

        live_run();
        second_run();

        /* Start: also when the checks fail (FSD 4.2), and also when the previous test is still being saved */
        int st = atomic_load(&s_state);
        if (armed && !was && st != ST_RECORDING) {
            uint32_t h = sampler_head();
            s_pending = true;
            s_pending_first = h > PRE_FRAMES ? h - PRE_FRAMES : 0;
        }
        /* After a restart of the processor the RLC can be armed already */
        if (armed && !s_pending && !s_wait_disarm && st != ST_RECORDING && st != ST_FINALIZING) { s_pending = true; s_pending_first = sampler_head() > PRE_FRAMES ? sampler_head() - PRE_FRAMES : 0; }
        if (s_pending && st != ST_RECORDING) {
            if (store_busy() || (st == ST_FINALIZING && atomic_load(&g_rec.active))) store_abort();
            else if (sampler_head() > 0) {
                s_pending = false;
                atomic_store(&s_calib, false);
                clock_lock(true);
                rec_start(s_pending_first);
            }
        }

        st = atomic_load(&s_state);
        if (st == ST_RECORDING) {
            rec_run();
        } else if (st == ST_FINALIZING) {
            if (!store_busy() && !atomic_load(&g_rec.active)) { clock_lock(false); atomic_store(&s_state, ST_NOT_READY); }
        } else if (atomic_load(&s_booted)) {
            atomic_store(&s_state, atomic_load(&s_calib) ? ST_CALIBRATE : s_required_ok ? ST_READY : ST_NOT_READY);
        }
        sounds(atomic_load(&s_state));
    }
}

void logic_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    s_buf = heap_caps_malloc(REC_FRAMES * sizeof(frame_t), MALLOC_CAP_SPIRAM);
    ESP_LOGI(TAG, "recording buffer %s, %u kB PSRAM left", s_buf ? "ok" : "MISSING", (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
    ESP_ERROR_CHECK(s_buf ? ESP_OK : ESP_ERR_NO_MEM);
    s_live.temp = NAN;
    xTaskCreatePinnedToCore(task, "logic", 8192, NULL, PRIO_LOGIC, NULL, 0);
}

void logic_booted(void) { atomic_store(&s_booted, true); }
state_t logic_state(void) { return atomic_load(&s_state); }
const char *logic_state_text(void)
{
    static const char *const n[] = {"BOOT", "NOT_READY", "READY", "RECORDING", "FINALIZING", "CALIBRATE"};
    return n[atomic_load(&s_state)];
}
bool logic_armed(void) { return atomic_load(&s_rlc) == RLC_ARMED; }
bool logic_busy(void) { int s = atomic_load(&s_state); return logic_armed() || s == ST_RECORDING || s == ST_FINALIZING; }
bool logic_has_warning(void) { return atomic_load(&s_warn); }
bool logic_alive(void)
{
    static uint32_t head; static int64_t at;
    int64_t now = esp_timer_get_time();
    uint32_t h = sampler_head();
    if (h != head) { head = h; at = now; }
    /* Writing internal flash holds up everything for a moment; that is not a crash */
    return now - atomic_load(&s_beat) < 1000000 && now - at < 1000000;
}

const char *logic_stop(void)
{
    if (atomic_load(&s_state) != ST_RECORDING) return "no recording in progress";
    atomic_store(&s_stop, true);
    return NULL;
}
void logic_settings_changed(void) { atomic_store(&s_new_settings, true); }

const char *logic_tare(void)
{
    if (logic_busy()) return "not while armed or recording";
    xSemaphoreTake(s_lock, portMAX_DELAY);
    bool ok = s_sec.valid;
    double raw = s_sec.thrust_raw;
    s_live.peak_t = s_live.peak_p = 0;
    xSemaphoreGive(s_lock);
    if (!ok) return "no readings from the load cell";
    settings_t s = settings_get();
    s.cal.thrust_zero = raw;
    if (!settings_set(&s)) return "could not save";
    logic_settings_changed();
    return NULL;
}
const char *logic_calibrate(bool on)
{
    if (on && logic_busy()) return "not while armed or recording";
    atomic_store(&s_calib, on);
    return NULL;
}

void logic_add_status(cJSON *j)
{
    static const char *const LV[] = {"ok", "warn", "fail"}, *const RL[] = {"none", "connected", "armed"};
    cJSON_AddStringToObject(j, "state", logic_state_text());
    cJSON_AddStringToObject(j, "rlc", RL[atomic_load(&s_rlc)]);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    cJSON *a = cJSON_AddArrayToObject(j, "checks");
    for (int i = 0; i < CK_COUNT; i++) {
        cJSON *c = cJSON_CreateObject();
        cJSON_AddStringToObject(c, "name", CHECK_NAME[i]);
        cJSON_AddStringToObject(c, "level", LV[s_check[i].level]);
        cJSON_AddStringToObject(c, "text", s_check[i].text);
        cJSON_AddItemToArray(a, c);
    }
    cJSON *r = cJSON_AddObjectToObject(j, "raw");
    if (s_sec.valid) {
        cJSON_AddNumberToObject(r, "thrust", round(s_sec.thrust_raw));
        cJSON_AddNumberToObject(r, "thrust_sd", round(s_sec.thrust_sd));
        cJSON_AddNumberToObject(r, "pressure", round(s_sec.pressure_raw));
        cJSON_AddNumberToObject(r, "pressure_sd", round(s_sec.pressure_sd));
    }
    xSemaphoreGive(s_lock);
    cJSON_AddNumberToObject(j, "battery", round(s_bat * 10) / 10);
    settings_t s = settings_get();
    cJSON_AddNumberToObject(j, "motor_n", round(fmax(0, (s.cal.thrust_zero - s.thrust_cal_zero) * s.cal.thrust_scale) * 10) / 10);
    cJSON *q = cJSON_AddObjectToObject(j, "rec");
    cJSON_AddNumberToObject(q, "id", g_rec.id);
    if (g_rec.id) {
        cJSON_AddStringToObject(q, "name", g_rec.name);
        cJSON_AddNumberToObject(q, "frames", atomic_load(&g_rec.total));
        cJSON_AddBoolToObject(q, "tc", g_rec.tc);
        cJSON *ev = cJSON_AddArrayToObject(q, "events");
        int n = g_rec.tr.n_events;
        for (int i = 0; i < n; i++) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddNumberToObject(e, "t", ((double)g_rec.tr.events[i].ms - (g_rec.tr.t0_source ? g_rec.tr.t0 : 0)) / 1000);
            cJSON_AddStringToObject(e, "text", event_text(g_rec.tr.events[i].id));
            cJSON_AddItemToArray(ev, e);
        }
    }
}
