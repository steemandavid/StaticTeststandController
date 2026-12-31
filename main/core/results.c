#include "results.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

void motor_class(char *out, size_t size, float impulse, float avg)
{
    if (impulse <= 1.25f) { snprintf(out, size, "<A"); return; }
    char c = 'A';
    float top = 2.5f;
    while (impulse > top && c < 'Z') { top *= 2; c++; }
    snprintf(out, size, "%c%.0f", c, (double)avg);
}

void results_compute(results_t *r, frame_get_t get, void *ctx, uint32_t n, const calib_t *c, double t0_ms,
                     float min_thrust, float propellant_kg)
{
    memset(r, 0, sizeof(*r));
    frame_t f;
    uint32_t first = 0, prev = 0, peak_seq = 0;
    double peak = -1e9, ppeak = -1e9;
    int16_t tmax = NO_TEMP;
    for (uint32_t i = 0; i < n && get(ctx, i, &f); i++) {
        if (i == 0) first = f.seq;
        else if (f.seq > prev + 1) r->lost += f.seq - prev - 1;
        prev = f.seq;
        double t = (get24(f.thrust) - c->thrust_zero) * c->thrust_scale;
        double p = (get24(f.pres) - c->pressure_zero) * c->pressure_scale;
        if (t > peak) { peak = t; peak_seq = f.seq - first; }
        if (p > ppeak) ppeak = p;
        if (f.temp != NO_TEMP && f.seq - first >= t0_ms && f.temp > tmax) {
            tmax = f.temp;
            r->max_temp_time = (f.seq - first - t0_ms) / 1000;
        }
        if (f.flags & FLAG_OVERRANGE) r->thrust_at_least = true;
        if (f.flags & FLAG_PRES_LIMIT) r->pressure_at_least = true;
    }
    if (tmax != NO_TEMP) { r->has_temp = true; r->max_temp = tmax * 0.25f; }
    if (!n) return;
    r->peak_thrust = peak;
    r->peak_pressure = ppeak;
    if (peak < min_thrust) return;

    /* Burn = first to last sample at or above 10% of the peak. A spike of one sample far from the peak does
     * not count: 5 ms in a row are needed. Impulse is the integral from time zero to the end of the burn. */
    double level = peak * 0.1, start = -1, end = -1, prev_t = 0, prev_ms = 0;
    double imp = 0, imp_end = 0, psum = 0, psum_end = 0;
    uint32_t pn = 0, pn_end = 0;
    int run = 0;
    for (uint32_t i = 0; i < n && get(ctx, i, &f); i++) {
        double ms = f.seq - first;
        double t = (get24(f.thrust) - c->thrust_zero) * c->thrust_scale;
        double p = (get24(f.pres) - c->pressure_zero) * c->pressure_scale;
        if (i && ms > t0_ms) imp += (t + prev_t) / 2 * (ms - prev_ms) / 1000;
        run = t >= level ? run + 1 : 0;
        if (run == 5 && start < 0) { start = ms - 4; }
        if (start >= 0) { psum += p; pn++; }
        if (run >= 5 || (f.seq - first == peak_seq && start >= 0)) { end = ms; imp_end = imp; psum_end = psum; pn_end = pn; }
        prev_t = t;
        prev_ms = ms;
    }
    if (start < 0 || end <= start) return;
    r->burn = true;
    r->burn_start = (start - t0_ms) / 1000;
    r->burn_end = (end - t0_ms) / 1000;
    r->ignition_delay = r->burn_start;
    r->burn_time = (end - start) / 1000;
    r->impulse = imp_end;
    r->avg_thrust = imp_end / r->burn_time;
    r->avg_pressure = pn_end ? psum_end / pn_end : 0;
    if (propellant_kg > 0) r->isp = r->impulse / (propellant_kg * 9.80665f);
    motor_class(r->motor_class, sizeof(r->motor_class), r->impulse, r->avg_thrust);
}

bool calib_fit(const double *raw, const double *value, int n, double *zero, double *scale, double *max_err)
{
    if (n < 2) return false;
    double mx = 0, my = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < n; i++) { mx += raw[i] / n; my += value[i] / n; }
    for (int i = 0; i < n; i++) { sxx += (raw[i] - mx) * (raw[i] - mx); sxy += (raw[i] - mx) * (value[i] - my); }
    if (!(sxx > 0)) return false;
    double a = sxy / sxx;
    if (!isfinite(a) || a == 0) return false;
    *scale = a;
    *zero = mx - my / a;
    *max_err = 0;
    for (int i = 0; i < n; i++) {
        double e = fabs((raw[i] - *zero) * a - value[i]);
        if (e > *max_err) *max_err = e;
    }
    return true;
}

/* Fixed point output: printf with floats takes far too long for 300 000 lines */
static char *put_uint(char *p, uint32_t v)
{
    char b[10]; int n = 0;
    do b[n++] = '0' + v % 10; while (v /= 10);
    while (n) *p++ = b[--n];
    return p;
}
static char *put_fixed(char *p, double v, int decimals)
{
    static const int pow10[] = {1, 10, 100, 1000};
    int64_t x = llround(v * pow10[decimals]);
    if (x < 0) { *p++ = '-'; x = -x; }
    if (x > 2000000000LL) x = 2000000000LL;
    p = put_uint(p, x / pow10[decimals]);
    if (decimals) {
        *p++ = '.';
        int rest = x % pow10[decimals];
        for (int d = decimals - 1; d >= 0; d--) *p++ = '0' + rest / pow10[d] % 10;
    }
    return p;
}

int csv_line(char *out, const frame_t *f, uint32_t first_seq, double t0_ms, const calib_t *c)
{
    char *p = out;
    int32_t t = get24(f->thrust), pr = get24(f->pres);
    p = put_fixed(p, (f->seq - first_seq - t0_ms) / 1000, 3); *p++ = ',';
    p = put_fixed(p, (t - c->thrust_zero) * c->thrust_scale, 2); *p++ = ',';
    p = put_fixed(p, (pr - c->pressure_zero) * c->pressure_scale, 2); *p++ = ',';
    if (f->temp != NO_TEMP) p = put_fixed(p, f->temp * 0.25, 2);
    *p++ = ',';
    p = put_fixed(p, t, 0); *p++ = ',';
    p = put_fixed(p, pr, 0); *p++ = ',';
    for (int i = 0; i < 4; i++) *p++ = f->digital & (1 << i) ? '1' : '0';
    *p++ = ','; *p++ = f->digital & DIG_TRIG ? '1' : '0';
    *p++ = ','; *p++ = f->digital & DIG_IGN ? '1' : '0';
    *p++ = ','; p = put_uint(p, f->flags);
    *p++ = '\n';
    *p = 0;
    return p - out;
}
