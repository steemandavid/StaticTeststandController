#pragma once
/* Results of a test (FSD 6.4), calibration fit (FSD 7) and the CSV lines (FSD 6.3) */
#include "frame.h"

typedef struct {
    double thrust_zero, thrust_scale;     /* N = (raw - zero) * scale */
    double pressure_zero, pressure_scale; /* bar = (raw - zero) * scale */
} calib_t;

typedef struct {
    bool burn;                 /* false: only the peaks are valid */
    float peak_thrust, avg_thrust, impulse, isp;
    float peak_pressure, avg_pressure;
    float ignition_delay, burn_time, burn_start, burn_end; /* s, from time zero */
    char motor_class[12];      /* "I310" */
    bool has_temp;
    float max_temp, max_temp_time;
    uint32_t lost;
    bool thrust_at_least, pressure_at_least; /* a limit was reached */
} results_t;

/* Returns frame i; may be called twice from 0 to n - 1, always in order */
typedef bool (*frame_get_t)(void *ctx, uint32_t i, frame_t *out);

/* t0_ms relative to the first frame. min_thrust: below this peak there was no burn. propellant_kg 0 = unknown */
void results_compute(results_t *r, frame_get_t get, void *ctx, uint32_t n, const calib_t *c, double t0_ms,
                     float min_thrust, float propellant_kg);
void motor_class(char *out, size_t size, float impulse, float avg);

/* Least squares through n points; false if impossible. max_err = largest deviation in units of y */
bool calib_fit(const double *raw, const double *value, int n, double *zero, double *scale, double *max_err);

#define CSV_HEADER "time_s,thrust_N,pressure_bar,temp_C,thrust_raw,pressure_raw,bw,trig,ign,flags\n"
int csv_line(char *out, const frame_t *f, uint32_t first_seq, double t0_ms, const calib_t *c); /* at most 128 bytes */
