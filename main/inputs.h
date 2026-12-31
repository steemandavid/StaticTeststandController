#pragma once
/* Exact edge times of the RLC lines and break wires, and the battery voltage */
#include <stdbool.h>
#include <stdint.h>

typedef enum { IN_ARM, IN_TRIG, IN_IGN, IN_BW1, IN_BW2, IN_BW3, IN_BW4, IN_COUNT } input_t;
typedef struct { int64_t us; uint8_t input; } edge_t; /* the signal came on, or the wire broke */

void inputs_init(void);
bool inputs_edge(edge_t *e);
void inputs_rearm(void); /* break wires report one edge, then wait for this */
float battery_read(void);
