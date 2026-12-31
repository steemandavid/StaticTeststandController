#pragma once
/* RLC, states, checks, start and end of a recording */
#include "cJSON.h"
#include "core/tracker.h"
#include "settings.h"
#include <stdatomic.h>

typedef enum { ST_BOOT, ST_NOT_READY, ST_READY, ST_RECORDING, ST_FINALIZING, ST_CALIBRATE } state_t;

/* The recording in progress, or the last one. Written by the logic task until `ended`, then used by the store task */
typedef struct {
    uint32_t id;               /* counts since power-up; 0 = none yet */
    char name[32];             /* folder */
    int64_t start_ms;          /* UTC of the first frame */
    int clock_src; int64_t clock_set; bool clock_ok;
    settings_t set;
    details_t det;
    calib_t cal;               /* thrust_zero = average of the 5 s before the start */
    double thrust_base, pressure_base;
    char warnings[8][72];
    int n_warnings;
    bool tc;
    float exc_v, bat_v;
    uint32_t first, first_seq; /* sampler frame number and seq of frame 0 */
    tracker_t tr;
    end_reason_t why;
    double t0_ms, bw_ms[4];    /* exact times, relative to frame 0 */
    float bat_min, peak_load_n;
    _Atomic uint32_t total;    /* frames so far */
    _Atomic uint32_t count;    /* of which in memory */
    _Atomic bool active, ended;
} record_t;
extern record_t g_rec;
bool rec_read(uint32_t i, frame_t *out);

void logic_start(void);
void logic_booted(void);
state_t logic_state(void);
const char *logic_state_text(void);
bool logic_armed(void);
bool logic_busy(void);          /* armed, recording or saving: commands are refused */
bool logic_has_warning(void);
bool logic_alive(void);

/* Commands: NULL = done, otherwise why not */
const char *logic_stop(void);
const char *logic_tare(void);
const char *logic_calibrate(bool on);
void logic_settings_changed(void);

typedef struct {
    float t, tmin, tmax, p, pmin, pmax, temp; /* thrust and pressure since the previous call */
    uint8_t digital;
    uint8_t flags;
    double rel_s;               /* time since time zero, or since the start; NAN when not recording */
    bool have_t0;
    float peak_t, peak_p;
    uint32_t rec_id, rec_total;
} live_t;
void logic_live(live_t *l);
void logic_add_status(cJSON *j);
