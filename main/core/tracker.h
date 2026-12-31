#pragma once
/* Decides when a recording ends (FSD 4.3-4.5). Fed with one frame per millisecond, all times in
 * milliseconds (float seconds would lose precision). Nothing here touches hardware. */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    float thrust_start_n, pressure_start_bar;
    float end_level_pct, end_stable_pct;
    uint32_t min_record_ms, max_record_ms, post_burn_ms, hard_max_ms;
} tracker_cfg_t;

typedef enum { T0_NONE, T0_IGN, T0_TRIG, T0_EVENT } t0_source_t;
typedef enum { END_NOT, END_COMPLETE, END_MISFIRE, END_ABORTED, END_NO_BURN, END_LIMIT, END_USER, END_FULL, END_INTERRUPTED, END_CABLE } end_reason_t;
typedef enum { EV_THRUST, EV_PRESSURE, EV_BW1, EV_BW2, EV_BW3, EV_BW4, EV_BURNOUT, EV_REBURN, EV_TRIG, EV_TRIG_OFF, EV_IGN, EV_DISARMED, EV_TC_LOST, EV_CABLE, EV_COUNT } event_id_t;

#define MAX_EVENTS 40
typedef struct { uint32_t ms; event_id_t id; } event_t;

typedef struct {
    uint32_t ms;       /* since the first frame of the recording */
    float thrust, pressure; /* above the baseline */
    float temp;        /* NAN = none */
    uint8_t bw;        /* broken wires */
    bool trig, ign, armed, connected; /* connected: the RLC still gives a signal */
} tracker_in_t;

typedef struct {
    tracker_cfg_t cfg;
    bool tc;               /* thermocouple condition in use */
    /* time zero */
    t0_source_t t0_source;
    uint32_t t0;
    bool ign_seen, trig_seen, trig_now, fired;
    uint32_t trig_ms;
    /* events */
    event_t events[MAX_EVENTS];
    int n_events;
    bool sensor_event;     /* thrust, pressure or break wire */
    uint32_t last_event;
    int up_t, up_p;
    bool ev_t, ev_p;
    uint8_t bw;
    uint32_t bw_changes[4], bw_first[4];
    bool bw_broke[4];
    /* burn */
    float sum_t, sum_p; int n;
    float peak_t, peak_p;
    int over;
    bool burning, burned;
    uint32_t burnout, last_activity;
    float min_t, max_t, min_p, max_p;
    /* arming */
    bool armed, was_armed, cable_lost;
    uint32_t disarm_ms;
    /* temperature */
    float temp_zero, temp_max;
    uint32_t temp_max_ms, temp_ok_ms;
    bool temp_seen, temp_after_zero, tc_lost;
    uint32_t now;
} tracker_t;

void tracker_init(tracker_t *t, const tracker_cfg_t *cfg, bool thermocouple, uint8_t bw_now);
end_reason_t tracker_step(tracker_t *t, const tracker_in_t *in);
bool tracker_temp_done(const tracker_t *t);
const char *end_reason_text(end_reason_t r);
const char *t0_text(t0_source_t s);
const char *event_text(event_id_t id);
