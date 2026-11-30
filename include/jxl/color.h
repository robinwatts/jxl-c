// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef JXL_COLOR_H_
#define JXL_COLOR_H_

#include <jxl/color_encoding.h>
#include <jxl/context.h>
#include <jxl/status.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Linear-light range for Rec. ITU-R BT.2408 tone mapping.
 * A sample of 1 is intensity_target nits. min_nits is the black point of the
 * source range. luminances are the relative RGB weights used to form the
 * tone-mapping luminance (sRGB 0.2126, 0.7152, 0.0722, or BT.2100
 * 0.2627, 0.6780, 0.0593).
 */
typedef struct {
    float luminances[3];
    float intensity_target;
    float min_nits;
} jxl_hdr_params;

/*
 * Map linear RGB onto a display whose white is target_display_luminance nits.
 * Output 1 is that display white. When detect_peak is non-zero, the source
 * peak is the lesser of intensity_target and the maximum sample luminance
 * times intensity_target. NULL planes, a NULL hdr, n == 0, or a non-positive
 * display luminance leave the samples unchanged.
 */
void jxl_color_tone_map(jxl_context *ctx, float *r, float *g, float *b, size_t n,
                        const jxl_hdr_params *hdr, float target_display_luminance, int detect_peak);

/* Same curve for a single linear luminance plane. */
void jxl_color_tone_map_luma(jxl_context *ctx, float *luma, size_t n, const jxl_hdr_params *hdr,
                             float target_display_luminance, int detect_peak);

/*
 * Remove or apply a transfer function in place.
 * intensity_target is the PQ peak: linear 1 is that many nits.
 * Linear, sRGB, BT.709, and PQ are implemented. HLG, DCI, gamma, and unknown
 * return JXL_ERROR_UNSUPPORTED and leave samples unchanged.
 */
jxl_status_t jxl_color_to_linear(jxl_context *ctx, float *samples, size_t n,
                                 jxl_transfer_function tf, float intensity_target);
jxl_status_t jxl_color_from_linear(jxl_context *ctx, float *samples, size_t n,
                                   jxl_transfer_function tf, float intensity_target);

#ifdef __cplusplus
}
#endif

#endif /* JXL_COLOR_H_ */
