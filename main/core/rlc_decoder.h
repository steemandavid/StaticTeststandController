#pragma once
/* ARM line of the RLC (FSD 2.1): 1 Hz = connected, 10 Hz = armed */
#include <stdbool.h>
#include <stdint.h>

typedef enum { RLC_NONE, RLC_CONNECTED, RLC_ARMED } rlc_state_t;
typedef struct {
    int64_t last_rise;
    int fast;          /* armed periods in a row */
    bool any;
    rlc_state_t state;
} rlc_decoder_t;

void rlc_rise(rlc_decoder_t *d, int64_t us);        /* a rising edge of the signal */
rlc_state_t rlc_poll(rlc_decoder_t *d, int64_t us); /* call regularly */
