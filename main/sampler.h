#pragma once
/* ADS1256, thermocouple converter and digital inputs: one frame per millisecond, on core 1 */
#include "core/frame.h"
#include "esp_err.h"

esp_err_t sampler_start(void);
uint32_t sampler_head(void);                   /* number of frames made so far */
bool sampler_read(uint32_t n, frame_t *out);   /* frame n; false if not there (any more) */
int64_t sampler_seq_us(uint32_t seq);          /* esp_timer time of a frame */
uint32_t sampler_good(void);                   /* frames with a good ADC reading */

typedef enum { TC_OPEN, TC_OK, TC_SHORT, TC_NO_CHIP } tc_state_t;
tc_state_t sampler_tc(void);

void sampler_set_rlc(bool armed, bool connected);
void sampler_expect_tc(bool on);               /* an open thermocouple counts as a fault */
void sampler_set_limits(int32_t over_raw, bool over_below, int32_t pressure_raw);
