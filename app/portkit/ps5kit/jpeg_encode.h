/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A small baseline JPEG encoder (4:2:0, the standard Huffman tables) for the live view of the
 * anonymous reports (ps5kit telemetry.c). */
#ifndef PS5KIT_JPEG_ENCODE_H
#define PS5KIT_JPEG_ENCODE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* rgb: width * height * 3 bytes. quality 1..100. Returns the JPEG's size, or 0 when it does not fit
 * in out_size bytes. */
size_t ps5kit_jpeg_encode(const unsigned char *rgb, uint32_t width, uint32_t height, int quality,
                           unsigned char *out, size_t out_size);

#ifdef __cplusplus
}
#endif
#endif
