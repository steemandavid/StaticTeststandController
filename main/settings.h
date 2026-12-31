#pragma once
/* Settings (FSD 6.6), the details of the next test, and the calibration history. On internal flash.
 * Wi-Fi names and passwords are not here: see wifi.c (NVS), so that they can never end up in an export or log. */
#include "cJSON.h"
#include "core/results.h"
#include "core/tracker.h"
#include <stdbool.h>

typedef enum { CAL_NONE, CAL_NOMINAL, CAL_DONE } cal_state_t;
typedef struct {
    calib_t cal;
    double thrust_cal_zero;    /* the empty stand, at the last calibration; thrust_zero moves with a tare */
    cal_state_t thrust_state, pressure_state;
    char thrust_date[32], pressure_date[32];
    float thrust_start_n, pressure_start_bar;
    float min_record_s, max_record_s, end_level_pct, end_stable_pct, post_burn_s;
    float load_cell_rated_n, load_cell_safe_n, pressure_range_bar, battery_min_v;
    char timezone[48];         /* POSIX form */
    bool cell_check;           /* the load cell was overloaded: check it with weights */
} settings_t;

typedef struct {
    char name[48], motor[32], notes[256];
    float propellant_g, expected_n;
} details_t;

extern const char *settings_note;  /* NULL, or what went wrong while loading */
void settings_init(void);          /* after the internal flash is mounted */
settings_t settings_get(void);
bool settings_set(const settings_t *s);
cJSON *settings_to_json(const settings_t *s);
const char *settings_from_json(settings_t *s, const cJSON *j); /* NULL = ok, otherwise the error */
tracker_cfg_t settings_tracker(const settings_t *s);

details_t details_get(void);
void details_set(const details_t *d);
cJSON *details_to_json(const details_t *d);
void details_from_json(details_t *d, const cJSON *j);

void cal_history_add(const cJSON *entry);
bool write_file(const char *path, const char *text);  /* through a temporary file */
char *read_file(const char *path, size_t max);        /* free() it */
