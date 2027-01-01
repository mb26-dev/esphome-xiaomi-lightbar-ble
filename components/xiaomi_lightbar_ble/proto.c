// SPDX-License-Identifier: GPL-3.0-or-later
#include "proto.h"
#include <string.h>
void frame_make(uint8_t f[FRAME], uint32_t id, uint8_t seq, uint8_t op, int8_t step)
{
    static const uint8_t h[8] = {0x53,0x39,0x14,0xdd,0x1c,0x49,0x34,0x12};
    memcpy(f, h, 8);
    f[8] = id >> 16; f[9] = id >> 8; f[10] = id; f[11] = 0xff;
    f[12] = seq; f[13] = op; f[14] = (uint8_t)step;
    uint16_t c = 0xfffe;
    for (int i = 0; i < 15; i++) {
        c ^= f[i] << 8;
        for (int j = 0; j < 8; j++) c = (c << 1) ^ ((c & 0x8000) ? 0x1021 : 0);
    }
    f[15] = c >> 8; f[16] = c;
}
/* BLE whitening sequence has period 127. */
static void whiten_seq(uint8_t ch, uint8_t w[127])
{
    uint8_t r[7] = {1};
    for (int i = 0; i < 6; i++) r[i+1] = (ch >> (5-i)) & 1;
    for (int n = 0; n < 127; n++) {
        uint8_t b = r[6]; w[n] = b;
        memmove(r+1, r, 6); r[0] = b; r[4] ^= b;
    }
}
size_t payload_make(uint8_t *out, size_t max, const uint8_t f[FRAME], const uint8_t *ch, int nch,
                    const uint8_t *off, int noff, int copies, int train)
{
    size_t n = 0;
    uint8_t w[127];
    for (int o = 0; o < noff; o++) for (int c = 0; c < nch; c++) {
        whiten_seq(ch[c], w);
        for (int k = 0; k < copies; k++) {
            if (n + train + FRAME > max) return n;
            for (int i = 0; i < train + FRAME; i++, n++) {
                uint8_t v = i < train ? 0x55 : f[i-train], b = 0;
                for (int j = 0; j < 8; j++) {
                    uint8_t want = (v >> (7-j)) & 1; /* lamp is MSB first, BLE is LSB first */
                    b |= (want ^ w[(8*(off[o]+n)+j) % 127]) << j;
                }
                out[n] = b;
            }
        }
    }
    return n;
}
