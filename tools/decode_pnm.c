// SPDX-License-Identifier: MIT OR Apache-2.0
/*
 * Decode one JPEG XL file to a Netpbm image.
 *
 *   decode_pnm input.jxl output
 *
 * The extension is chosen from the image:
 *   .pgm   integer grayscale, no extra channels
 *   .ppm   integer RGB, no extra channels
 *   .pfm   float grayscale or RGB, no extra channels
 *   .pam   alpha, CMYK, or any other extra channel
 *
 * CMYK is recognized from the ICC profile signature. Planes are written in
 * decoder order: color channels, then extra channels (black, alpha, spots).
 * An ICC profile, when the file has one, is written beside the image as
 * <stem>.icc. Orientation is left to the decoder; these are the pixels
 * jxl_decoder_render returns.
 *
 * XYB is storage. When the file is XYB-encoded, the tool asks the decoder to
 * render in the tagged RGB encoding, or in sRGB when the tag itself is XYB.
 * A gray image is requested as gray sRGB. An RGB ICC profile is requested as
 * the output so those pixels match the sidecar.
 *
 *   decode_pnm --sdr input.jxl output
 *
 * --sdr tone-maps a floating-point image to 8-bit sRGB. The source range is
 * the codestream ToneMapping tag: [min_nits, intensity_target] mapped onto a
 * 255-nit display (Rec. ITU-R BT.2408). Integer images ignore the switch.
 */

#include "jxl/decode.h"

#include "render/color/tone_map.h"
#include "render/color_transform.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_file(const char *path, uint8_t **out, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if (f == NULL) {
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0 || (sz = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = (uint8_t *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf);
        fclose(f);
        return -1;
    }
    fclose(f);
    *out = buf;
    *out_len = (size_t)sz;
    return 0;
}

static jxl_color_encoding srgb_encoding(void) {
    jxl_color_encoding enc;
    memset(&enc, 0, sizeof(enc));
    enc.color_space = JXL_COLOR_SPACE_RGB;
    enc.white_point = JXL_WHITE_POINT_D65;
    enc.primaries = JXL_PRIMARIES_SRGB;
    enc.transfer_function = JXL_TRANSFER_FUNCTION_SRGB;
    enc.rendering_intent = JXL_RENDERING_INTENT_RELATIVE;
    return enc;
}

/* XYB stays inside the decoder. The rendered samples are the tagged color. */
static jxl_status_t request_xyb_output(jxl_decoder *dec, const jxl_decoder_info *info) {
    jxl_color_encoding gray;
    if (!info->xyb_encoded) {
        return JXL_OK;
    }
    /*
     * A gray ICC profile is one channel. XYB expands to three before the
     * color transform, and that transform cannot target a one-channel profile,
     * so gray is requested as sRGB gray instead.
     */
    if (info->color.color_space == JXL_COLOR_SPACE_GRAY) {
        gray = srgb_encoding();
        gray.color_space = JXL_COLOR_SPACE_GRAY;
        if (!info->have_icc && info->color.white_point != 0) {
            gray = info->color;
        }
        return jxl_decoder_request_color_encoding(dec, gray);
    }
    if (info->have_icc && info->icc != NULL && info->icc_len > 0) {
        return jxl_decoder_request_icc(dec, info->icc, info->icc_len);
    }
    if (info->color.color_space == JXL_COLOR_SPACE_RGB) {
        return jxl_decoder_request_color_encoding(dec, info->color);
    }
    return jxl_decoder_request_color_encoding(dec, srgb_encoding());
}

static int icc_is_cmyk(const uint8_t *icc, size_t len) {
    return icc != NULL && len >= 20 && memcmp(icc + 16, "CMYK", 4) == 0;
}

static int host_little_endian(void) {
    uint16_t n = 1;
    return *(unsigned char *)&n == 1;
}

static void stem_path(char *dst, size_t dst_len, const char *path) {
    const char *base;
    const char *dot;
    size_t n;
    base = path;
    dot = NULL;
    for (n = 0; path[n] != '\0'; ++n) {
        if (path[n] == '/' || path[n] == '\\') {
            base = path + n + 1;
            dot = NULL;
        } else if (path[n] == '.') {
            dot = path + n;
        }
    }
    if (dot == NULL || dot == base) {
        snprintf(dst, dst_len, "%s", path);
        return;
    }
    n = (size_t)(dot - path);
    if (n >= dst_len) {
        n = dst_len - 1;
    }
    memcpy(dst, path, n);
    dst[n] = '\0';
}

static int write_bytes(FILE *f, const void *data, size_t len) {
    return fwrite(data, 1, len, f) == len;
}

static uint32_t sample_maxval(uint32_t bits) {
    if (bits == 0 || bits > 16) {
        return bits > 16 ? 65535u : 255u;
    }
    return (1u << bits) - 1u;
}

static uint16_t quantize(float sample, uint32_t maxval) {
    float scaled;
    if (sample < 0.0f) {
        sample = 0.0f;
    } else if (sample > 1.0f) {
        sample = 1.0f;
    }
    scaled = sample * (float)maxval + 0.5f;
    if (scaled > (float)maxval) {
        return (uint16_t)maxval;
    }
    return (uint16_t)scaled;
}

static const char *pam_tupltype(int cmyk, int gray, int have_alpha) {
    if (cmyk && have_alpha) {
        return "CMYK_ALPHA";
    }
    if (cmyk) {
        return "CMYK";
    }
    if (gray && have_alpha) {
        return "GRAYSCALE_ALPHA";
    }
    if (have_alpha) {
        return "RGB_ALPHA";
    }
    if (gray) {
        return "GRAYSCALE";
    }
    return "RGB";
}

static int write_icc(const char *stem, const uint8_t *icc, size_t icc_len) {
    char path[1024];
    FILE *f;
    if (snprintf(path, sizeof(path), "%s.icc", stem) >= (int)sizeof(path)) {
        fprintf(stderr, "output path too long\n");
        return -1;
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "cannot write %s\n", path);
        return -1;
    }
    if (!write_bytes(f, icc, icc_len)) {
        fclose(f);
        fprintf(stderr, "short write %s\n", path);
        return -1;
    }
    fclose(f);
    printf("%s\n", path);
    return 0;
}

static jxl_transfer_function_i transfer_internal(jxl_transfer_function tf) {
    switch (tf) {
    case JXL_TRANSFER_FUNCTION_LINEAR:
        return JXL_TRANSFER_LINEAR_I;
    case JXL_TRANSFER_FUNCTION_SRGB:
        return JXL_TRANSFER_SRGB_I;
    case JXL_TRANSFER_FUNCTION_709:
        return JXL_TRANSFER_BT709_I;
    case JXL_TRANSFER_FUNCTION_PQ:
        return JXL_TRANSFER_PQ_I;
    case JXL_TRANSFER_FUNCTION_HLG:
        return JXL_TRANSFER_HLG_I;
    default:
        return JXL_TRANSFER_LINEAR_I;
    }
}

/* Map HDR linear light onto 8-bit sRGB. src[0..colors) are replaced by owned copies. */
static int tone_map_to_sdr(jxl_context *ctx, const jxl_decoder_info *info, int cmyk, size_t n,
                           uint32_t planes, const float **src, float **owned) {
    uint32_t colors;
    uint32_t i;
    jxl_transfer_function_i tf;
    jxl_hdr_params hdr;
    float intensity;
    float knee;

    if (cmyk || planes == 0 || n == 0) {
        return 0;
    }
    colors = info->color.color_space == JXL_COLOR_SPACE_GRAY ? 1u : 3u;
    if (colors > planes) {
        colors = planes;
    }
    if (colors != 1u && colors != 3u) {
        return 0;
    }
    intensity = info->intensity_target > 0.0f ? info->intensity_target : 255.0f;
    knee = info->linear_below;
    if (info->tone_mapping_relative) {
        knee *= intensity;
    }
    fprintf(stderr, "sdr: [%.4g, %.4g] nits -> 255 nits, linear_below %.4g nits\n", info->min_nits,
            intensity, knee);

    tf = info->have_icc ? JXL_TRANSFER_LINEAR_I : transfer_internal(info->color.transfer_function);
    if (tf == JXL_TRANSFER_HLG_I) {
        fprintf(stderr, "sdr: HLG samples are tone-mapped as linear light\n");
        tf = JXL_TRANSFER_LINEAR_I;
    }
    for (i = 0; i < colors; ++i) {
        owned[i] = (float *)malloc(n * sizeof(float));
        if (owned[i] == NULL) {
            return -1;
        }
        memcpy(owned[i], src[i], n * sizeof(float));
        jxl_color_transform_apply_inverse_transfer(ctx, owned[i], n, tf, intensity);
    }
    memset(&hdr, 0, sizeof(hdr));
    if (info->color.primaries == JXL_PRIMARIES_2100 ||
        info->color.transfer_function == JXL_TRANSFER_FUNCTION_PQ ||
        info->color.transfer_function == JXL_TRANSFER_FUNCTION_HLG) {
        hdr.luminances[0] = 0.2627f;
        hdr.luminances[1] = 0.6780f;
        hdr.luminances[2] = 0.0593f;
    } else {
        hdr.luminances[0] = 0.2126f;
        hdr.luminances[1] = 0.7152f;
        hdr.luminances[2] = 0.0722f;
    }
    hdr.intensity_target = intensity;
    hdr.min_nits = info->min_nits;
    if (colors == 1u) {
        jxl_color_tone_map_luma(ctx, owned[0], n, &hdr, 255.0f, 0);
    } else {
        jxl_color_tone_map(ctx, owned[0], owned[1], owned[2], n, &hdr, 255.0f, 0);
    }
    for (i = 0; i < colors; ++i) {
        jxl_color_transform_apply_forward_transfer(ctx, owned[i], n, JXL_TRANSFER_SRGB_I, 255.0f);
        src[i] = owned[i];
    }
    return 0;
}

static int write_image(const char *stem, jxl_context *ctx, const jxl_decoder_info *info,
                       const jxl_render *render, int cmyk, int sdr) {
    uint32_t width = jxl_render_width(render);
    uint32_t height = jxl_render_height(render);
    uint32_t planes = jxl_render_num_planes(render);
    uint32_t maxval;
    int gray;
    int is_float;
    int use_pam;
    int use_pfm;
    const char *ext;
    char path[1024];
    FILE *f;
    const float **src;
    float *owned[3];
    uint32_t p;
    uint32_t y;

    if (width == 0 || height == 0 || planes == 0) {
        fprintf(stderr, "empty render\n");
        return -1;
    }
    gray = !cmyk && info->color.color_space == JXL_COLOR_SPACE_GRAY;
    is_float = info->sample_type == JXL_SAMPLE_FLOAT;
    if (sdr && is_float) {
        is_float = 0;
    }
    use_pam = cmyk || info->have_alpha || (gray ? planes != 1u : planes != 3u);
    use_pfm = is_float && !use_pam;
    if (use_pfm) {
        ext = ".pfm";
    } else if (use_pam) {
        ext = ".pam";
    } else if (gray) {
        ext = ".pgm";
    } else {
        ext = ".ppm";
    }

    src = (const float **)calloc(planes, sizeof(src[0]));
    if (src == NULL) {
        return -1;
    }
    owned[0] = NULL;
    owned[1] = NULL;
    owned[2] = NULL;
    for (p = 0; p < planes; ++p) {
        src[p] = jxl_render_plane(render, p);
        if (src[p] == NULL) {
            free(src);
            fprintf(stderr, "missing plane %u\n", p);
            return -1;
        }
    }
    if (sdr && info->sample_type == JXL_SAMPLE_FLOAT) {
        if (tone_map_to_sdr(ctx, info, cmyk, (size_t)width * (size_t)height, planes, src, owned) !=
            0) {
            free(owned[0]);
            free(owned[1]);
            free(owned[2]);
            free(src);
            fprintf(stderr, "out of memory\n");
            return -1;
        }
    }

    if (snprintf(path, sizeof(path), "%s%s", stem, ext) >= (int)sizeof(path)) {
        free(owned[0]);
        free(owned[1]);
        free(owned[2]);
        free(src);
        fprintf(stderr, "output path too long\n");
        return -1;
    }
    f = fopen(path, "wb");
    if (f == NULL) {
        free(owned[0]);
        free(owned[1]);
        free(owned[2]);
        free(src);
        fprintf(stderr, "cannot write %s\n", path);
        return -1;
    }

    if (use_pfm) {
        int bottom;
        fprintf(f, "%s\n%u %u\n%s\n", planes == 1 ? "Pf" : "PF", width, height,
                host_little_endian() ? "-1.0" : "1.0");
        for (bottom = (int)height - 1; bottom >= 0; --bottom) {
            uint32_t x;
            y = (uint32_t)bottom;
            for (x = 0; x < width; ++x) {
                for (p = 0; p < planes; ++p) {
                    float s = src[p][(size_t)y * width + x];
                    if (!write_bytes(f, &s, sizeof(s))) {
                        fclose(f);
                        free(owned[0]);
                        free(owned[1]);
                        free(owned[2]);
                        free(src);
                        return -1;
                    }
                }
            }
        }
    } else {
        uint8_t *row;
        size_t row_bytes;
        int two_byte;
        maxval = (sdr && info->sample_type == JXL_SAMPLE_FLOAT)
                     ? 255u
                     : (info->sample_type == JXL_SAMPLE_FLOAT ? 65535u
                                                              : sample_maxval(info->bits_per_sample));
        two_byte = maxval > 255u;
        row_bytes = (size_t)width * planes * (two_byte ? 2u : 1u);
        row = (uint8_t *)malloc(row_bytes);
        if (row == NULL) {
            fclose(f);
            free(owned[0]);
            free(owned[1]);
            free(owned[2]);
            free(src);
            return -1;
        }
        if (use_pam) {
            fprintf(f,
                    "P7\nWIDTH %u\nHEIGHT %u\nDEPTH %u\nMAXVAL %u\nTUPLTYPE %s\nENDHDR\n",
                    width, height, planes, maxval, pam_tupltype(cmyk, gray, info->have_alpha));
        } else {
            fprintf(f, "%s\n%u %u\n%u\n", gray ? "P5" : "P6", width, height, maxval);
        }
        for (y = 0; y < height; ++y) {
            uint32_t x;
            size_t o = 0;
            for (x = 0; x < width; ++x) {
                for (p = 0; p < planes; ++p) {
                    uint16_t q = quantize(src[p][(size_t)y * width + x], maxval);
                    if (two_byte) {
                        row[o++] = (uint8_t)(q >> 8);
                        row[o++] = (uint8_t)q;
                    } else {
                        row[o++] = (uint8_t)q;
                    }
                }
            }
            if (!write_bytes(f, row, row_bytes)) {
                free(row);
                fclose(f);
                free(owned[0]);
                free(owned[1]);
                free(owned[2]);
                free(src);
                return -1;
            }
        }
        free(row);
    }

    fclose(f);
    free(owned[0]);
    free(owned[1]);
    free(owned[2]);
    free(src);
    printf("%s\n", path);
    return 0;
}

int main(int argc, char **argv) {
    jxl_context *ctx = NULL;
    jxl_decoder *dec = NULL;
    jxl_render *render = NULL;
    jxl_decoder_info info;
    uint8_t *file = NULL;
    size_t file_len = 0;
    uint8_t *icc = NULL;
    size_t icc_len = 0;
    char stem[1024];
    int cmyk;
    int sdr = 0;
    int argi = 1;
    jxl_status_t st;
    int rc = 1;

    if (argc >= 2 && strcmp(argv[1], "--sdr") == 0) {
        sdr = 1;
        argi = 2;
    }
    if (argc - argi != 2) {
        fprintf(stderr, "usage: %s [--sdr] input.jxl output\n", argv[0]);
        return 2;
    }
    if (read_file(argv[argi], &file, &file_len) != 0) {
        fprintf(stderr, "cannot read %s\n", argv[argi]);
        return 1;
    }
    if (jxl_context_create(NULL, &ctx) != JXL_OK || jxl_decoder_create(ctx, NULL, &dec) != JXL_OK) {
        fprintf(stderr, "decoder setup failed\n");
        goto done;
    }
    st = jxl_decoder_feed(dec, file, file_len);
    free(file);
    file = NULL;
    if (st != JXL_OK || (st = jxl_decoder_try_init(dec)) != JXL_OK ||
        (st = jxl_decoder_get_info(dec, &info)) != JXL_OK) {
        fprintf(stderr, "header: %s (%s)\n", jxl_decoder_last_error(dec), jxl_status_string(st));
        goto done;
    }
    cmyk = info.have_icc && icc_is_cmyk(info.icc, info.icc_len);
    if ((st = request_xyb_output(dec, &info)) != JXL_OK) {
        fprintf(stderr, "color request: %s (%s)\n", jxl_decoder_last_error(dec),
                jxl_status_string(st));
        goto done;
    }
    if (info.have_icc && info.icc_len > 0) {
        icc = (uint8_t *)malloc(info.icc_len);
        if (icc == NULL) {
            goto done;
        }
        memcpy(icc, info.icc, info.icc_len);
        icc_len = info.icc_len;
    }
    st = jxl_decoder_render(ctx, dec, &render);
    if (st != JXL_OK) {
        fprintf(stderr, "render: %s (%s)\n", jxl_decoder_last_error(dec), jxl_status_string(st));
        goto done;
    }
    if (sdr && info.sample_type != JXL_SAMPLE_FLOAT) {
        fprintf(stderr, "--sdr ignored: image is not floating point\n");
        sdr = 0;
    }
    stem_path(stem, sizeof(stem), argv[argi + 1]);
    if (write_image(stem, ctx, &info, render, cmyk, sdr) != 0) {
        goto done;
    }
    if (icc != NULL && write_icc(stem, icc, icc_len) != 0) {
        goto done;
    }
    rc = 0;

done:
    free(icc);
    free(file);
    if (render != NULL) {
        jxl_render_destroy(ctx, render);
    }
    if (dec != NULL) {
        jxl_decoder_destroy(ctx, dec);
    }
    if (ctx != NULL) {
        jxl_context_destroy(ctx);
    }
    return rc;
}
