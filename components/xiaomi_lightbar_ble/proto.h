// SPDX-License-Identifier: GPL-3.0-or-later
// Frame format: lamperez/xiaomi-lightbar-nrf24. Carried inside BLE LE 2M advertising packets.
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FRAME 17
void frame_make(uint8_t f[FRAME], uint32_t id, uint8_t seq, uint8_t op, int8_t step);
/* Fill out[] with copies of the frame, pre-whitened per channel and header-length guess. */
size_t payload_make(uint8_t *out, size_t max, const uint8_t f[FRAME], const uint8_t *ch, int nch,
                    const uint8_t *off, int noff, int copies, int train);
#ifdef __cplusplus
}
#endif
