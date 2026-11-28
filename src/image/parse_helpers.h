// SPDX-License-Identifier: MIT OR Apache-2.0
#ifndef JXL_IMAGE_PARSE_HELPERS_H_
#define JXL_IMAGE_PARSE_HELPERS_H_

#include "image_internal.h"

jxl_bs_status_t jxl_image_skip_name(jxl_bs *bs);
jxl_bs_status_t jxl_color_encoding_parse(jxl_bs *bs, jxl_color_encoding_parsed *out);
/* is_float_out and exponent_bits_out may be NULL. Integer samples set both to 0. */
jxl_bs_status_t jxl_bit_depth_parse(jxl_bs *bs, uint32_t *bits_per_sample_out, int *is_float_out,
                                    uint32_t *exponent_bits_out);
jxl_bs_status_t jxl_extensions_parse(jxl_bs *bs);
jxl_bs_status_t skip_extra_channel(jxl_bs *bs);
jxl_bs_status_t jxl_extra_channel_parse(jxl_bs *bs, int *is_alpha_out, int *alpha_associated_out,
                                        uint32_t *bit_depth_out, uint32_t *dim_shift_out);
/* Reads the ToneMapping bundle into out. Defaults must already be set. */
jxl_bs_status_t jxl_tone_mapping_parse(jxl_bs *bs, jxl_parsed_image_header *out);
void jxl_opsin_inverse_set_defaults(jxl_opsin_inverse_parsed *out);
jxl_bs_status_t jxl_opsin_inverse_parse(jxl_bs *bs, jxl_opsin_inverse_parsed *out);
jxl_bs_status_t skip_opsin_inverse(jxl_bs *bs);
jxl_bs_status_t skip_f16_array(jxl_bs *bs, size_t count);
jxl_bs_status_t jxl_animation_header_parse(jxl_bs *bs, jxl_parsed_image_header *out);
jxl_bs_status_t skip_animation_header(jxl_bs *bs, int *have_timecodes_out);

#endif /* JXL_IMAGE_PARSE_HELPERS_H_ */
