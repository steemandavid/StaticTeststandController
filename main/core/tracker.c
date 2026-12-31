#include "tracker.h"
#include <math.h>
#include <string.h>

#define AVG_MS          10    /* burnout and stability work on 10 ms averages */
#define PERSIST_MS      20
#define TRIG_LEAD_MS    2000  /* RLC: TRIG rises 2 s before ignition */
#define TRIG_FIRED_MS   2500  /* an aborted countdown drops TRIG before ignition; longer means fired */
#define ABORT_MS        20000
#define TEMP_STEP       0.5f
#define TEMP_RISE       5.0f
#define TC_LOST_MS      1000

static float max2(float a, float b) { return a > b ? a : b; }

static void event(tracker_t *t, event_id_t id, uint32_t ms)
{
    if (t->n_events < MAX_EVENTS) t->events[t->n_events++] = (event_t){ms, id};
}

static void set_t0(tracker_t *t, t0_source_t src, uint32_t ms)
{
    /* IGN beats TRIG beats the first event */
    if (t->t0_source != T0_NONE && t->t0_source <= src) return;
    t->t0_source = src;
    t->t0 = ms;
    t->temp_after_zero = false; /* the temperature at time zero changes with it */
}

static void sensor_event(tracker_t *t, event_id_t id, uint32_t ms)
{
    event(t, id, ms);
    t->sensor_event = true;
    t->last_event = t->now;
    set_t0(t, T0_EVENT, ms);
}

void tracker_init(tracker_t *t, const tracker_cfg_t *cfg, bool thermocouple, uint8_t bw_now)
{
    memset(t, 0, sizeof(*t));
    t->cfg = *cfg;
    t->tc = thermocouple;
    t->bw = bw_now;
    t->temp_max = -1000;
}

static void quiet_restart(tracker_t *t, float th, float p)
{
    t->last_activity = t->now;
    t->min_t = t->max_t = th;
    t->min_p = t->max_p = p;
}

static void burn_step(tracker_t *t, float th, float p)
{
    const tracker_cfg_t *c = &t->cfg;
    if (th > t->peak_t) t->peak_t = th;
    if (p > t->peak_p) t->peak_p = p;
    float lt = max2(c->thrust_start_n, t->peak_t * c->end_level_pct / 100);
    float lp = max2(c->pressure_start_bar, t->peak_p * c->end_level_pct / 100);
    bool high = th > lt || p > lp;

    if (high) {
        if (!t->burning && ++t->over * AVG_MS >= PERSIST_MS) {
            if (t->burned) event(t, EV_REBURN, t->now);
            t->burning = t->burned = true;
        }
        if (t->burned) quiet_restart(t, th, p);
        return;
    }
    t->over = 0;
    if (t->burning) {
        t->burning = false;
        t->burnout = t->now;
        event(t, EV_BURNOUT, t->now);
        quiet_restart(t, th, p);
        return;
    }
    if (!t->burned) return;
    if (th < t->min_t) t->min_t = th;
    if (th > t->max_t) t->max_t = th;
    if (p < t->min_p) t->min_p = p;
    if (p > t->max_p) t->max_p = p;
    /* A floor of 10% of the start threshold: 3% of a peak of nothing would never be stable */
    float st = max2(t->peak_t * c->end_stable_pct / 100, c->thrust_start_n * 0.1f);
    float sp = max2(t->peak_p * c->end_stable_pct / 100, c->pressure_start_bar * 0.1f);
    if (t->max_t - t->min_t > st || t->max_p - t->min_p > sp) quiet_restart(t, th, p);
}

static void temp_step(tracker_t *t, float temp)
{
    if (!t->tc || t->tc_lost) return;
    if (isnan(temp)) {
        /* The 5 s before arming can lack readings, when it was plugged in just then */
        if (t->temp_seen && t->now - t->temp_ok_ms > TC_LOST_MS) {
            t->tc_lost = true;
            event(t, EV_TC_LOST, t->now);
        }
        return;
    }
    t->temp_ok_ms = t->now;
    t->temp_seen = true;
    if (t->t0_source != T0_NONE && t->now >= t->t0 && !t->temp_after_zero) {
        t->temp_after_zero = true;
        t->temp_zero = t->temp_max = temp;
        t->temp_max_ms = t->now;
    } else if (temp >= t->temp_max + TEMP_STEP) {
        t->temp_max = temp;
        t->temp_max_ms = t->now;
    }
}

bool tracker_temp_done(const tracker_t *t)
{
    if (!t->tc || t->tc_lost || !t->temp_after_zero) return true;
    if (t->temp_max - t->temp_zero < TEMP_RISE) return true;
    return t->now - t->temp_max_ms >= t->temp_max_ms - t->t0;
}

end_reason_t tracker_step(tracker_t *t, const tracker_in_t *in)
{
    const tracker_cfg_t *c = &t->cfg;
    t->now = in->ms;

    /* RLC */
    if (in->armed) {
        t->armed = t->was_armed = true;
    } else if (t->armed) {
        t->armed = false;
        t->disarm_ms = in->ms;
        event(t, EV_DISARMED, in->ms);
    }
    if (t->was_armed && !in->connected && !t->cable_lost) {
        t->cable_lost = true; /* the motor may still be fired: from here on this is no aborted test */
        event(t, EV_CABLE, in->ms);
    }
    if (in->ign && !t->ign_seen) {
        t->ign_seen = t->fired = true;
        event(t, EV_IGN, in->ms);
        set_t0(t, T0_IGN, in->ms);
    }
    if (in->trig && !t->trig_now) {
        t->trig_now = t->trig_seen = true;
        t->trig_ms = in->ms;
        event(t, EV_TRIG, in->ms);
    } else if (!in->trig && t->trig_now) {
        t->trig_now = false;
        event(t, EV_TRIG_OFF, in->ms);
    }
    if (t->trig_now && !t->fired && in->ms - t->trig_ms >= TRIG_FIRED_MS) {
        t->fired = true;
        set_t0(t, T0_TRIG, t->trig_ms + TRIG_LEAD_MS);
    }

    /* Events */
    uint8_t diff = (in->bw ^ t->bw) & 0x0F;
    for (int i = 0; diff && i < 4; i++) {
        if (!(diff & (1 << i))) continue;
        t->bw_changes[i]++;
        t->last_activity = t->last_event = in->ms;
        if ((in->bw & (1 << i)) && !t->bw_broke[i]) {
            t->bw_broke[i] = true;
            t->bw_first[i] = in->ms;
            sensor_event(t, EV_BW1 + i, in->ms);
        }
    }
    t->bw = in->bw;
    t->up_t = in->thrust > c->thrust_start_n ? t->up_t + 1 : 0;
    t->up_p = in->pressure > c->pressure_start_bar ? t->up_p + 1 : 0;
    if (!t->ev_t && t->up_t >= PERSIST_MS) { t->ev_t = true; sensor_event(t, EV_THRUST, in->ms - PERSIST_MS + 1); }
    if (!t->ev_p && t->up_p >= PERSIST_MS) { t->ev_p = true; sensor_event(t, EV_PRESSURE, in->ms - PERSIST_MS + 1); }

    /* Burn and temperature */
    t->sum_t += in->thrust; t->sum_p += in->pressure;
    if (++t->n >= AVG_MS) {
        burn_step(t, t->sum_t / t->n, t->sum_p / t->n);
        t->sum_t = t->sum_p = 0;
        t->n = 0;
        temp_step(t, in->temp);
    }

    /* The end */
    if (in->ms >= c->hard_max_ms) return END_LIMIT;
    if (t->armed || t->trig_now) return END_NOT; /* the RLC is still busy */
    uint32_t since0 = t->t0_source != T0_NONE && in->ms > t->t0 ? in->ms - t->t0 : 0;
    if (t->burned) {
        if (!t->burning && since0 >= c->min_record_ms && in->ms - t->last_activity >= c->post_burn_ms && tracker_temp_done(t))
            return END_COMPLETE;
        return END_NOT;
    }
    if (t->fired) return since0 >= c->max_record_ms && tracker_temp_done(t) ? END_MISFIRE : END_NOT;
    if (t->sensor_event)
        return since0 >= c->min_record_ms && in->ms - t->last_event >= c->post_burn_ms ? END_NO_BURN : END_NOT;
    if (t->cable_lost) return in->ms - t->disarm_ms >= c->max_record_ms ? END_CABLE : END_NOT;
    if (t->trig_seen) return in->ms - t->trig_ms >= c->min_record_ms ? END_ABORTED : END_NOT;
    return in->ms - t->disarm_ms >= ABORT_MS ? END_ABORTED : END_NOT;
}

const char *end_reason_text(end_reason_t r)
{
    static const char *const s[] = {"running", "complete", "fired, no burn seen", "ABORTED", "events without a burn",
                                    "15 min limit", "stopped by user", "memory full, no SD card", "interrupted",
                                    "RLC cable lost, no burn seen"};
    return s[r];
}
const char *t0_text(t0_source_t s)
{
    static const char *const n[] = {"none", "IGN", "TRIG + 2.000 s", "first event"};
    return n[s];
}
const char *event_text(event_id_t id)
{
    static const char *const n[EV_COUNT] = {"thrust", "pressure", "break wire 1", "break wire 2", "break wire 3", "break wire 4",
        "burnout", "new burn", "TRIG on", "TRIG off", "IGN", "disarmed", "thermocouple lost", "RLC signal lost"};
    return n[id];
}
