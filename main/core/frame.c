#include "frame.h"

uint32_t crc32_update(uint32_t crc, const void *data, size_t len)
{
    static uint32_t table[256];
    if (!table[1]) {
        uint32_t t[256];
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        for (int i = 255; i >= 0; i--) table[i] = t[i]; /* [1] is among the last: a second caller never sees half a table */
    }
    const uint8_t *p = data;
    crc = ~crc;
    while (len--) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

static uint32_t block_crc(const block_t *b)
{
    uint32_t c = crc32_update(0, b, offsetof(block_head_t, crc));
    return crc32_update(c, b->text, sizeof(b->text));
}

void block_seal(block_t *b, uint32_t index, uint16_t count)
{
    b->head = (block_head_t){.magic = BLOCK_MAGIC, .index = index, .count = count, .version = FORMAT_VERSION};
    b->head.crc = block_crc(b);
}

bool block_valid(const block_t *b, uint32_t index)
{
    return b->head.magic == BLOCK_MAGIC && b->head.index == index && b->head.version == FORMAT_VERSION &&
           b->head.count <= (index ? BLOCK_FRAMES : sizeof(b->text)) && b->head.crc == block_crc(b);
}
