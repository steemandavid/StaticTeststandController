/* Writes a small data.bin and its CSV with the firmware's own code: make_file data.bin data.csv */
#include "../../main/core/results.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int main(int argc, char **argv)
{
    (void)argc;
    static frame_t f[1000]; static block_t b;
    calib_t c = {1000.25, 3.654e-4, 805306, 4.967e-5};
    FILE *o = fopen(argv[1], "wb"), *t = fopen(argv[2], "w");
    char line[160];
    srand(3);
    for (int i = 0; i < 1000; i++) {
        f[i] = (frame_t){.seq = 5000 + i + (i > 700), .temp = i % 7 ? i - 300 : NO_TEMP, .digital = rand(), .flags = rand(), .slow = rand()};
        put24(f[i].thrust, rand() % 16777216 - 8388608); put24(f[i].pres, rand() % 8388608);
        csv_line(line, &f[i], 5000, 123.456, &c); fputs(line, t);
    }
    memcpy(b.text, "{\"a\":1}", 7); block_seal(&b, 0, 7); fwrite(&b, 1, sizeof b, o);
    for (int k = 0, i = 1; k < 1000; k += BLOCK_FRAMES, i++) {
        int n = 1000 - k < BLOCK_FRAMES ? 1000 - k : BLOCK_FRAMES;
        memset(&b, 0, sizeof b); memcpy(b.frames, f + k, n * sizeof(frame_t)); block_seal(&b, i, n); fwrite(&b, 1, sizeof b, o);
    }
    return fclose(o) | fclose(t);
}
