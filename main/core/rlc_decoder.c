#include "rlc_decoder.h"

#define ARMED_LOST_US 300000  /* armed pattern stopped */
#define LOST_US       2500000 /* no RLC any more */

void rlc_rise(rlc_decoder_t *d, int64_t us)
{
    int64_t p = us - d->last_rise;
    if (d->any && p < 2000) return; /* bounce */
    bool had = d->any;
    d->any = true;
    d->last_rise = us;
    if (!had) return;
    if (p >= 70000 && p <= 130000) {
        if (d->fast < 3) d->fast++;
        if (d->fast >= 3) d->state = RLC_ARMED;
    } else {
        d->fast = 0;
        if (p >= 700000 && p <= 1300000) d->state = RLC_CONNECTED;
        else if (d->state == RLC_ARMED) d->state = RLC_CONNECTED;
    }
}

rlc_state_t rlc_poll(rlc_decoder_t *d, int64_t us)
{
    if (!d->any) return d->state = RLC_NONE;
    int64_t age = us - d->last_rise;
    if (age > LOST_US) {
        d->any = false;
        d->fast = 0;
        d->state = RLC_NONE;
    } else if (age > ARMED_LOST_US) {
        d->fast = 0;
        if (d->state == RLC_ARMED) d->state = RLC_CONNECTED;
    }
    return d->state;
}
