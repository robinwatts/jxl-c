// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef JXL_DECODE_H_
#define JXL_DECODE_H_

#include <jxl/context.h>
#include <jxl/status.h>
#include <jxl/types.h>

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned reserved; /* must be 0 for v1 */
} jxl_decoder_options;

/*
 * Decoder borrows ctx for allocation; ctx must outlive dec.
 * jxl_decoder_destroy and jxl_decoder_render require the same ctx passed to create.
 */
jxl_status_t jxl_decoder_create(jxl_context *ctx, const jxl_decoder_options *opts,
                                jxl_decoder **out);
void jxl_decoder_destroy(jxl_context *ctx, jxl_decoder *dec);

jxl_status_t jxl_decoder_feed(jxl_decoder *dec, const uint8_t *data, size_t len);
jxl_status_t jxl_decoder_try_init(jxl_decoder *dec);

const jxl_image_header *jxl_decoder_header(const jxl_decoder *dec);

typedef enum {
    JXL_SAMPLE_UINT = 0,
    JXL_SAMPLE_FLOAT = 1,
} jxl_sample_type;

/*
 * Image description available after jxl_decoder_try_init, before render.
 *
 * width and height are the display size: orientations 5..8 swap the codestream
 * axes, matching jxl_image_header and the rendered image.
 * owidth and oheight are that same pixel grid before orientation is applied.
 * Orientations 1..4 leave them equal to width and height; 5..8 swap the axes.
 * orientation is the EXIF-style value from the codestream, 1..8. 1 is upright.
 * The codestream has no DPI. have_intrinsic_size is the optional suggested
 * display size in pixels; otherwise width and height are the pixel size.
 * When have_icc is set, icc/icc_len are the colorspace and color.color_space is
 * the only defined field of color. icc is borrowed from dec until destroy.
 * When the metadata bundle is the all-default encoding, color is sRGB and
 * xyb_encoded is 1 (pixels are stored in XYB).
 * intensity_target and min_nits are the codestream ToneMapping range in nits.
 * They are 255 and 0 when that bundle is absent or marked all-default.
 * have_tone_mapping is 1 when the file stored a non-default bundle.
 * linear_below is absolute nits, or a fraction of the display peak when
 * tone_mapping_relative is set.
 */
typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t owidth;
    uint32_t oheight;
    uint32_t orientation;
    int have_alpha;
    int alpha_premultiplied;
    jxl_sample_type sample_type;
    uint32_t bits_per_sample;
    uint32_t exponent_bits;
    int have_intrinsic_size;
    uint32_t intrinsic_width;
    uint32_t intrinsic_height;
    int xyb_encoded;
    int have_tone_mapping;
    float intensity_target;
    float min_nits;
    int tone_mapping_relative;
    float linear_below;
    int have_icc;
    jxl_color_encoding color;
    const uint8_t *icc;
    size_t icc_len;
} jxl_decoder_info;

/* JXL_NEED_MORE_DATA until jxl_decoder_try_init succeeds. */
jxl_status_t jxl_decoder_get_info(const jxl_decoder *dec, jxl_decoder_info *out);

/*
 * Returns the first Exif aux box, if any. Payload bytes are borrowed from dec
 * until jxl_decoder_destroy. When status is JXL_EXIF_DECODING, feed more input
 * and call again. Invalid Exif box layout returns JXL_ERROR_INVALID_INPUT.
 */
jxl_status_t jxl_decoder_first_exif(const jxl_decoder *dec, jxl_exif_metadata *out);

jxl_status_t jxl_decoder_request_icc(jxl_decoder *dec, const uint8_t *icc, size_t len);
jxl_status_t jxl_decoder_request_color_encoding(jxl_decoder *dec,
                                                jxl_color_encoding enc);

jxl_status_t jxl_decoder_set_crop(jxl_decoder *dec, const jxl_crop *crop);

/* Renders keyframe 0 (same as jxl_decoder_render_keyframe(dec, 0, …)). */
jxl_status_t jxl_decoder_render(jxl_context *ctx, jxl_decoder *dec, jxl_render **out);

/* Renders the given keyframe index (0 .. jxl_decoder_num_keyframes(dec)-1). */
jxl_status_t jxl_decoder_render_keyframe(jxl_context *ctx, jxl_decoder *dec,
                                         uint32_t keyframe_index, jxl_render **out);

uint32_t jxl_decoder_num_keyframes(const jxl_decoder *dec);

/*
 * Animation timing metadata. Requires jxl_decoder_try_init.
 * Returns JXL_ERROR_UNSUPPORTED when the image is not animated.
 */
jxl_status_t jxl_decoder_animation(const jxl_decoder *dec, jxl_animation_header *out);

uint32_t    jxl_render_width(const jxl_render *r);
uint32_t    jxl_render_height(const jxl_render *r);
uint32_t    jxl_render_num_planes(const jxl_render *r);
uint32_t    jxl_render_keyframe_index(const jxl_render *r);
uint32_t    jxl_render_duration(const jxl_render *r);
uint32_t    jxl_render_timecode(const jxl_render *r);

/*
 * Frame presentation duration in seconds as a rational (numer/denom).
 * When duration_ticks is UINT32_MAX, numer is duration_ticks and denom is 0.
 * When anim is NULL or TPS is zero, numer is duration_ticks and denom is 1.
 */
void jxl_animation_frame_duration_rational(const jxl_animation_header *anim,
                                         uint32_t duration_ticks, uint32_t *numer_out,
                                         uint32_t *denom_out);

typedef enum {
    JXL_RENDER_PLANE_F32 = 0,
    JXL_RENDER_PLANE_I16,
    JXL_RENDER_PLANE_I32,
} jxl_render_plane_kind;

jxl_render_plane_kind jxl_render_get_plane_kind(const jxl_render *r, uint32_t plane);

/*
 * Raw i16 modular samples for plane (no bit-depth normalization). NULL if plane is f32/i32.
 * width/height are the modular grid dimensions (may differ from jxl_render_width/height).
 */
const int16_t *jxl_render_plane_i16(const jxl_render *r, uint32_t plane, uint32_t *width,
                                    uint32_t *height);

/*
 * Normalized f32 samples. Materializes lazily when the plane is still integer storage.
 */
const float *jxl_render_plane(const jxl_render *r, uint32_t plane);
const uint8_t *jxl_render_icc(const jxl_render *r, size_t *len);
void jxl_render_destroy(jxl_context *ctx, jxl_render *r);

const char *jxl_decoder_last_error(const jxl_decoder *dec);

#if defined(JXL_C_ENABLE_JBR) && JXL_C_ENABLE_JBR
typedef enum {
    JXL_JPEG_RECONSTRUCTION_UNAVAILABLE = 0,
    JXL_JPEG_RECONSTRUCTION_DECODING,
    JXL_JPEG_RECONSTRUCTION_NEED_MORE_DATA,
    JXL_JPEG_RECONSTRUCTION_AVAILABLE,
    JXL_JPEG_RECONSTRUCTION_INVALID,
} jxl_jpeg_reconstruction_status;

jxl_jpeg_reconstruction_status jxl_decoder_jpeg_reconstruction_status(const jxl_decoder *dec);

/*
 * Reconstructs the original JPEG bitstream when jbrd data is available.
 * On success, *jpeg_out receives an allocated buffer (free with jxl_context allocator).
 */
jxl_status_t jxl_decoder_reconstruct_jpeg(jxl_decoder *dec, uint8_t **jpeg_out, size_t *jpeg_len);
#endif

#ifdef __cplusplus
}
#endif

#endif /* JXL_DECODE_H_ */
