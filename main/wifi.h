#pragma once
/* Own access point on channel 6, plus known networks (FSD 5.6). Names and passwords live in NVS only */
#include "cJSON.h"
#include <stdbool.h>
void wifi_start(void);
void wifi_reset(void);                 /* new access point password, known networks forgotten; restarts */
void wifi_hold(bool on);               /* no searching or joining while the RLC is armed */
bool wifi_search(void);                /* look for known networks now */
bool wifi_check_password(const char *p);
cJSON *wifi_to_json(void);             /* no passwords */
const char *wifi_from_json(const cJSON *j); /* NULL = saved; used after a restart */
int wifi_channel(void);
bool wifi_joined(void);
void wifi_print_password(void);        /* on the USB console */
