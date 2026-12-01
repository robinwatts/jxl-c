// SPDX-License-Identifier: MIT OR Apache-2.0
// Also available under the BSD-style license in LICENSE-BSD and the patent
// grant in src/encoder/PATENTS (see NOTICE).
#ifndef JXL_SIMPLE_LOSSLESS_H_
#define JXL_SIMPLE_LOSSLESS_H_

#include <jxl/context.h>
#include <jxl/status.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t num_channels;
    uint32_t bits_per_sample;
    int big_endian;
    int effort;
    uint32_t reserved; /* must be 0 for v1 */
    /* 0: G, GA, RGB, or RGBA. 1: CMYK (4 channels) or CMYK+alpha (5). */
    int cmyk;
} jxl_simple_lossless_image_desc;

/*
 * Modular lossless encode. Input is interleaved samples:
 * G, GA, RGB, RGBA, CMYK, or CMYK+alpha. 8-bit uses one byte per channel,
 * >8-bit uses 16-bit samples (little-endian in the buffer unless big_endian is set).
 * CMYK is three color channels plus a black extra channel.
 *
 * On success, *jxl_out receives an allocated buffer (free with jxl_free(ctx, *jxl_out)).
 */
jxl_status_t jxl_simple_lossless_encode(jxl_context *ctx,
                                        const jxl_simple_lossless_image_desc *desc,
                                        const uint8_t *pixels, size_t row_stride,
                                        uint8_t **jxl_out, size_t *jxl_len);

#ifdef __cplusplus
}
#endif

#endif /* JXL_SIMPLE_LOSSLESS_H_ */
