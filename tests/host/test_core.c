/* Runs on a PC: gcc, see scripts/test_host.sh */
#include "../../main/core/frame.h"
#include "../../main/core/results.h"
#include "../../main/core/rlc_decoder.h"
#include "../../main/core/tracker.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d %s  ", __func__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---- RLC ---- */
static void test_rlc(void)
{
    rlc_decoder_t d = {0};
    int64_t t = 0;
    CHECK(rlc_poll(&d, 0) == RLC_NONE, " ");
    for (int i = 0; i < 3; i++) { rlc_rise(&d, t); t += 1000000; }
    CHECK(rlc_poll(&d, t) == RLC_CONNECTED, "%d", d.state);
    int64_t a = t;
    for (int i = 0; i < 4; i++) { CHECK(rlc_poll(&d, t) != RLC_ARMED, "too early %d", i); rlc_rise(&d, t); t += 100000; }
    CHECK(rlc_poll(&d, t - 100000) == RLC_ARMED, "after %lld us", (long long)(t - a));
    for (int i = 0; i < 100; i++) { rlc_rise(&d, t); t += 100000; CHECK(rlc_poll(&d, t) == RLC_ARMED, " "); }
    /* the RLC goes back to 1 Hz: up to 1 s without an edge, still connected */
    CHECK(rlc_poll(&d, t + 700000) == RLC_CONNECTED, " ");
    t += 900000; rlc_rise(&d, t);
    CHECK(rlc_poll(&d, t) == RLC_CONNECTED, " ");
    CHECK(rlc_poll(&d, t + 2600000) == RLC_NONE, " ");
    /* 50 Hz hum and random noise never arm */
    memset(&d, 0, sizeof d);
    for (int i = 0; i < 500; i++) { rlc_rise(&d, i * 20000); CHECK(rlc_poll(&d, i * 20000) == RLC_NONE, "hum"); }
}

/* ---- simulated test ---- */
typedef struct {
    int abort_trig_ms;       /* >0: countdown aborted, TRIG lasts this long */
    double cable;            /* s after ignition the RLC cable is unplugged, 0 = never */
    bool no_trig, no_ign, no_fire, still_armed;
    double (*thrust)(double s);   /* s after ignition */
    double (*temp)(double s);     /* NULL = no thermocouple */
    double tc_off;           /* s after ignition the thermocouple comes loose, 0 = never */
    double bw1;              /* s after ignition, 0 = never */
    double thrust_noise;
} sim_t;
typedef struct { end_reason_t why; double end_s; tracker_t t; } sim_result_t;

static const tracker_cfg_t CFG = {20, 5, 10, 3, 60000, 300000, 20000, 900000};
#define T_ARM  5000
#define T_TRIG 11000
#define T_IGN  13000

static sim_result_t run(sim_t s)
{
    sim_result_t r = {0};
    tracker_init(&r.t, &CFG, s.temp != NULL, 0);
    srand(1);
    for (uint32_t ms = 0; ms < 1000000; ms++) {
        double x = ms / 1000.0 - T_IGN / 1000.0;
        tracker_in_t in = {.ms = ms, .temp = NAN};
        in.armed = ms >= T_ARM && (s.still_armed || ms < (s.no_trig ? 15000 : T_IGN + 4000));
        in.trig = !s.no_trig && ms >= T_TRIG && ms < (uint32_t)(s.abort_trig_ms ? T_TRIG + s.abort_trig_ms : T_IGN + 4000);
        in.ign = !s.no_trig && !s.abort_trig_ms && !s.no_ign && ms >= T_IGN && ms < T_IGN + 1000;
        in.connected = !(s.cable && x > s.cable);
        if (!in.connected) in.armed = in.trig = false;
        double th = s.thrust && x >= 0 ? s.thrust(x) : 0;
        in.thrust = th + s.thrust_noise * (rand() / (double)RAND_MAX - .5);
        in.pressure = th / 6;
        if (s.bw1 && x > s.bw1) in.bw = 1;
        if (s.temp && !(s.tc_off && x > s.tc_off)) in.temp = floor(s.temp(x < 0 ? 0 : x) * 4) / 4;
        r.why = tracker_step(&r.t, &in);
        if (r.why) { r.end_s = x; return r; }
    }
    return r;
}

static double burn(double s, double from, double to, double n) { return s >= from && s < to ? n : 0; }
static double normal(double s) { return burn(s, .2, 1.6, 300); }
static double chuff(double s) { return burn(s, .1, .4, 60) + burn(s, 4, 5.3, 400); }
static double b26(double s) { return burn(s, .3, 26.3, 200); }
static double b100(double s) { return burn(s, .3, 100.3, 200); }
static double tail(double s) { return s < .3 ? 0 : s < 2 ? 300 : 300 * exp(-(s - 2) / 8); }
static double second(double s) { return burn(s, .2, 50, 300) + burn(s, 65, 67, 200); }
static double shifted(double s) { return s < .2 ? 0 : s < 1.6 ? 300 : 18; } /* I400: settles 6% higher */
static double temp90(double s) { return s < 90 ? 20 + s : 110 - (s - 90) * .3; }
static double temp_flat(double s) { return 20 + sin(s) * 1.5; }
static double temp_up(double s) { return 20 + s * .2; }
static double temp20(double s) { return s < 20 ? 20 + 3 * s : 80 - (s - 20) * .5; }

static void test_end(void)
{
    sim_result_t r = run((sim_t){.thrust = normal, .thrust_noise = 1});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 60) < .1, "%d %.2f", r.why, r.end_s);
    CHECK(r.t.t0_source == T0_IGN && r.t.t0 == T_IGN, "%u", r.t.t0);
    r = run((sim_t){.thrust = shifted, .thrust_noise = 1});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 60) < .1, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.thrust = chuff}); /* T-32 */
    CHECK(r.why == END_COMPLETE && r.end_s >= 60, "%.2f", r.end_s);
    r = run((sim_t){.thrust = b26});   /* T-33 */
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 60) < .1, "%.2f", r.end_s);
    r = run((sim_t){.thrust = b100});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 120.3) < .1, "%.2f", r.end_s);
    r = run((sim_t){.thrust = tail});
    CHECK(r.why == END_COMPLETE && r.end_s >= 60, "%.2f", r.end_s);
    r = run((sim_t){.thrust = second});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 87) < .1, "%.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .bw1 = 55});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 75) < .1, "%.2f", r.end_s);
    r = run((sim_t){0}); /* T-47 misfire */
    CHECK(r.why == END_MISFIRE && fabs(r.end_s - 300) < .1, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.no_ign = true}); /* igniter tap not fitted */
    CHECK(r.why == END_MISFIRE && r.t.t0_source == T0_TRIG && r.t.t0 == T_IGN, "%d %u", r.why, r.t.t0);
    r = run((sim_t){.no_ign = true, .thrust = normal}); /* TRIG replaces the first event as time zero */
    CHECK(r.why == END_COMPLETE && r.t.t0_source == T0_TRIG && r.t.t0 == T_IGN, "%d %u", r.why, r.t.t0);
    r = run((sim_t){.no_trig = true}); /* T-31: disarmed at 15 s */
    CHECK(r.why == END_ABORTED && fabs(r.end_s + 13 - 35) < .1, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.abort_trig_ms = 1500});
    CHECK(r.why == END_ABORTED && fabs(r.end_s + 13 - 71) < .1, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.no_trig = true, .thrust = normal}); /* pushed on the stand while armed */
    CHECK(r.why == END_COMPLETE && r.t.t0_source == T0_EVENT && abs((int)r.t.t0 - T_IGN - 200) <= 1, "%d %u", r.why, r.t.t0);
    r = run((sim_t){.no_trig = true, .cable = -5}); /* T-39 */
    CHECK(r.why == END_CABLE && r.end_s > 290, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.no_trig = true, .cable = -5, .thrust = b26});
    CHECK(r.why == END_COMPLETE && r.end_s >= 60, "%d %.2f", r.why, r.end_s);
    r = run((sim_t){.thrust = normal, .still_armed = true});
    CHECK(r.why == END_LIMIT, "%d", r.why);
}

static void test_temperature(void) /* T-48 */
{
    sim_result_t r = run((sim_t){.thrust = normal, .temp = temp90});
    CHECK(r.why == END_COMPLETE && fabs(r.end_s - 180) < 1.5, "%.2f", r.end_s);
    CHECK(r.end_s >= 179, "%.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .temp = temp_flat});
    CHECK(fabs(r.end_s - 60) < .1, "flat %.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .temp = temp20}); /* peak at 20 s: 60 s wins */
    CHECK(fabs(r.end_s - 60) < .1, "early peak %.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .temp = temp90, .tc_off = 40});
    CHECK(fabs(r.end_s - 60) < .1 && r.t.tc_lost, "lost %.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .temp = temp90, .tc_off = 100});
    CHECK(fabs(r.end_s - 101) < .2 && r.t.tc_lost, "lost late %.2f", r.end_s);
    r = run((sim_t){.thrust = normal, .temp = temp_up});
    CHECK(r.why == END_LIMIT && fabs(r.end_s + 13 - 900) < .1, "%d %.2f", r.why, r.end_s);
}

/* ---- results ---- */
static frame_t *fr; static uint32_t nfr;
static bool get(void *c, uint32_t i, frame_t *o) { (void)c; if (i >= nfr) return false; *o = fr[i]; return true; }
static void test_results(void)
{
    nfr = 30000; fr = calloc(nfr, sizeof *fr);
    calib_t c = {1000, 3.654e-4, 805306, 4.967e-5};
    for (uint32_t i = 0; i < nfr; i++) { /* time zero at 5 s; 300 N from 5.2 s to 6.7 s, 50 bar */
        double th = i >= 5200 && i < 6700 ? 300 : 0;
        fr[i].seq = 777 + i + (i > 20000 ? 3 : 0);
        put24(fr[i].thrust, lround(th / c.thrust_scale + c.thrust_zero));
        put24(fr[i].pres, lround(th / 6 / c.pressure_scale + c.pressure_zero));
        fr[i].temp = i < 15000 ? 80 + i / 100 : 230 - (i - 15000) / 100;
    }
    put24(fr[25000].thrust, 1000 + 200 / 3.654e-4); /* a spike of one sample does not extend the burn */
    results_t r;
    results_compute(&r, get, NULL, nfr, &c, 5000, 20, .25);
    CHECK(r.burn && fabs(r.peak_thrust - 300) < .1, "%f", r.peak_thrust);
    CHECK(fabs(r.burn_time - 1.499) < .002, "%f", r.burn_time);
    CHECK(fabs(r.impulse - 450) < 450 * .005, "%f", r.impulse);
    CHECK(fabs(r.ignition_delay - .2) < .002, "%f", r.ignition_delay);
    CHECK(fabs(r.avg_pressure - 50) < .2, "%f", r.avg_pressure);
    CHECK(fabs(r.isp - 450 / (.25 * 9.80665)) < 1, "%f", r.isp);
    CHECK(!strcmp(r.motor_class, "I300"), "%s", r.motor_class);
    CHECK(r.lost == 3, "%u", r.lost);
    CHECK(r.has_temp && fabs(r.max_temp - 57.5) < .3 && fabs(r.max_temp_time - 10) < .2, "%f %f", r.max_temp, r.max_temp_time);

    char line[160];
    int n = csv_line(line, &fr[5200], 777, 5000, &c);
    CHECK(n < 128 && !strcmp(line, "0.200,300.00,50.00,33.00,822018,1811950,0000,0,0,0\n") , "%s", line);
    fr[0].temp = NO_TEMP; fr[0].digital = DIG_IGN | 2; fr[0].flags = 17;
    csv_line(line, &fr[0], 777, 5000, &c);
    CHECK(!strncmp(line, "-5.000,0.00,0.00,,1000,805306,0100,0,1,17", 41), "%s", line);
    put24(fr[0].thrust, -8388608); CHECK(get24(fr[0].thrust) == -8388608, " ");
    put24(fr[0].thrust, -5); CHECK(get24(fr[0].thrust) == -5, " ");

    char m[12];
    motor_class(m, 12, 396, 310); CHECK(!strcmp(m, "I310"), "%s", m);
    motor_class(m, 12, 2.5, 5); CHECK(!strcmp(m, "A5"), "%s", m);
    motor_class(m, 12, 641, 500); CHECK(!strcmp(m, "J500"), "%s", m);
}

static void test_fit_and_blocks(void)
{
    double raw[] = {1200, 270000, 541000, 1075000}, val[] = {0, 98.1, 196.2, 392.4}, z, s, e;
    CHECK(calib_fit(raw, val, 4, &z, &s, &e) && fabs((541000 - z) * s - 196.2) < 1 && e < 1, "%f %g %f", z, s, e);
    double same[] = {5, 5}; CHECK(!calib_fit(same, val, 2, &z, &s, &e), " ");
    CHECK(crc32_update(0, "123456789", 9) == 0xCBF43926u, " ");
    uint32_t c = crc32_update(0, "1234", 4); CHECK(crc32_update(c, "56789", 5) == 0xCBF43926u, " ");
    static block_t b;
    memset(&b, 7, sizeof b);
    block_seal(&b, 3, 200);
    CHECK(block_valid(&b, 3) && !block_valid(&b, 4), " ");
    b.frames[100].slow ^= 1; CHECK(!block_valid(&b, 3), " ");
}

int main(void)
{
    test_rlc(); test_end(); test_temperature(); test_results(); test_fit_and_blocks();
    printf("%d checks, %d failed\n", checks, fails);
    return fails != 0;
}
