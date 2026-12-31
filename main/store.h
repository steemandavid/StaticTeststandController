#pragma once
/* SD card and internal flash (FSD 6.1, 6.2) */
#include "cJSON.h"
#include "core/frame.h"
#include "esp_http_server.h"
#include <stdbool.h>

typedef enum { SD_NONE, SD_FAULT, SD_FULL, SD_OK } sd_state_t;
void store_init(void);            /* mounts the internal flash; call before settings_init */
void store_start(void);
sd_state_t store_sd(void);
bool store_int_ok(void);
bool store_int_room(void);        /* a full recording fits */
bool store_busy(void);            /* saving a recording */
void store_abort(void);           /* the RLC is armed again: finish quickly if there is a good SD copy */
bool store_writing_ok(void);      /* the SD card takes the present recording */
const char *store_step(void);
void store_add_status(cJSON *j);
void store_new_name(char *out, size_t size, int64_t start_ms, bool clock_ok);
cJSON *rec_header(void);          /* the part of test.json that is known at the start */

/* For the web server; NULL = ok. store: "sd" or "int" */
bool store_name_ok(const char *name);
cJSON *store_list(void);
const char *store_delete(const char *name, const char *store);
const char *store_restore(const char *name);
const char *store_details(const char *name, const cJSON *details);
const char *store_set_date(const char *name, int64_t start_ms);
/* Reading holds the files; stop as soon as logic_busy() */
bool store_lock(int ms);
void store_unlock(void);
