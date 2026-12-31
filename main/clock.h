#pragma once
/* DS3231 and the rules for setting the clock (FSD 6.5). System time is UTC */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum { CLOCK_NONE, CLOCK_RTC, CLOCK_LAPTOP, CLOCK_NTP } clock_source_t;
void clock_init(void);
void clock_lock(bool on);                 /* no changes from arming until the recording is saved */
bool clock_offer(int64_t unix_ms, clock_source_t src); /* true: accepted or not needed */
bool clock_valid(void);
bool clock_recent(void);                  /* set within the last 30 days */
bool clock_has_rtc(void);
int64_t clock_now_ms(void);
void clock_last_set(clock_source_t *src, int64_t *unix_s);
void clock_iso(int64_t unix_ms, char *out, size_t size);    /* 2026-12-28T14:30:15+01:00 */
void clock_folder(int64_t unix_ms, char *out, size_t size); /* 2026-12-28_14-30-15 */
const char *clock_source_text(clock_source_t s);
