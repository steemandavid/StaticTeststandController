#pragma once
/* One sample set per millisecond, and the block format of data.bin (FSD 6.1). No hardware calls in core/. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FRAME_RATE_HZ 1000
#define FRAME_US      1000
#define NO_TEMP       INT16_MIN

/* digital */
#define DIG_BW_MASK 0x0F /* bit 0-3: break wire 1-4, 1 = broken */
#define DIG_TRIG    0x10
#define DIG_IGN     0x20
#define DIG_ARMED   0x40
#define DIG_RLC     0x80 /* RLC connected */

/* flags (FSD 6.3) */
#define FLAG_LOST       1
#define FLAG_OVERRANGE  2
#define FLAG_PRES_LIMIT 4
#define FLAG_ADC_RESET  8
#define FLAG_TC_FAULT   16

/* What the slow slot holds follows from seq % 8 */
typedef enum { SLOW_EXC, SLOW_SP, SLOW_SN } slow_ch_t;
static inline slow_ch_t slow_channel(uint32_t seq)
{
    return (seq & 7) == 0 ? SLOW_SP : (seq & 7) == 4 ? SLOW_SN : SLOW_EXC;
}

typedef struct __attribute__((packed)) {
    uint32_t seq;       /* milliseconds since sampling started; a gap means lost samples */
    uint8_t thrust[3];  /* 24-bit signed, little endian, gain 64 */
    uint8_t pres[3];    /* same, gain 1 */
    int16_t slow;       /* upper 16 bits of the slow channel */
    int16_t temp;       /* 0.25 degC units, NO_TEMP = none */
    uint8_t digital;
    uint8_t flags;
} frame_t;
_Static_assert(sizeof(frame_t) == 16, "frame size");

static inline int32_t get24(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] << 8 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 24) >> 8;
}
static inline void put24(uint8_t *p, int32_t v)
{
    p[0] = v & 0xFF; p[1] = (v >> 8) & 0xFF; p[2] = (v >> 16) & 0xFF;
}

/* ADC code <-> volt. VREF = 2.5 V, full scale = 2 * VREF / gain */
#define ADC_FULL 8388607.0
#define CODE_TO_V(code, gain) ((code) * (5.0 / (gain)) / ADC_FULL)
#define V_TO_CODE(v, gain)    ((v) / (5.0 / (gain)) * ADC_FULL)
#define SHUNT_OHM 120.0

/* data.bin = blocks of 4096 bytes. Block 0 holds a JSON text, the others up to 255 frames. */
#define BLOCK_SIZE   4096
#define BLOCK_FRAMES 255
#define BLOCK_MAGIC  0x424C5453u /* "STLB" */
#define FORMAT_VERSION 1

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t index;
    uint16_t count;   /* frames in this block; block 0: length of the text */
    uint16_t version;
    uint32_t crc;     /* CRC-32 of the 12 bytes above and the 4080 bytes after this header */
} block_head_t;

typedef struct {
    block_head_t head;
    union {
        frame_t frames[BLOCK_FRAMES];
        char text[BLOCK_SIZE - sizeof(block_head_t)];
    };
} block_t;
_Static_assert(sizeof(block_t) == BLOCK_SIZE, "block size");

uint32_t crc32_update(uint32_t crc, const void *data, size_t len); /* start with 0, same result as zlib */
void block_seal(block_t *b, uint32_t index, uint16_t count);
bool block_valid(const block_t *b, uint32_t index);
