// SPDX-License-Identifier: MIT OR Apache-2.0
#include "jxl/decode.h"

#include "test_helpers.h"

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
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return -1;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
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

static int oriented_size_ok(const jxl_decoder_info *info) {
    if (info->orientation >= 5u && info->orientation <= 8u) {
        return info->owidth == info->height && info->oheight == info->width;
    }
    return info->owidth == info->width && info->oheight == info->height;
}

static int load_info(jxl_context *ctx, const char *dir, const char *name, jxl_decoder **dec_out,
                     jxl_decoder_info *info) {
    char path[1024];
    uint8_t *file = NULL;
    size_t file_len = 0;
    jxl_decoder *dec = NULL;
    const jxl_image_header *header;

    snprintf(path, sizeof(path), "%s/%s/input.jxl", dir, name);
    if (read_file(path, &file, &file_len) != 0) {
        fprintf(stderr, "missing %s\n", path);
        return 0;
    }
    if (jxl_decoder_create(ctx, NULL, &dec) != JXL_OK) {
        free(file);
        return 0;
    }
    if (jxl_decoder_feed(dec, file, file_len) != JXL_OK) {
        fprintf(stderr, "%s: feed failed\n", name);
        jxl_decoder_destroy(ctx, dec);
        free(file);
        return 0;
    }
    free(file);
    if (jxl_decoder_try_init(dec) != JXL_OK) {
        fprintf(stderr, "%s: try_init failed\n", name);
        jxl_decoder_destroy(ctx, dec);
        return 0;
    }
    header = jxl_decoder_header(dec);
    if (header == NULL || jxl_decoder_get_info(dec, info) != JXL_OK) {
        fprintf(stderr, "%s: info failed\n", name);
        jxl_decoder_destroy(ctx, dec);
        return 0;
    }
    if (info->width != header->width || info->height != header->height || !oriented_size_ok(info)) {
        fprintf(stderr, "%s: info size %ux%u stored %ux%u orient %u header %ux%u\n", name, info->width,
                info->height, info->owidth, info->oheight, info->orientation, header->width,
                header->height);
        jxl_decoder_destroy(ctx, dec);
        return 0;
    }
    if (info->bits_per_sample != header->bit_depth) {
        fprintf(stderr, "%s: bits %u header %u\n", name, info->bits_per_sample, header->bit_depth);
        jxl_decoder_destroy(ctx, dec);
        return 0;
    }
    if (dec_out != NULL) {
        *dec_out = dec;
    } else {
        jxl_decoder_destroy(ctx, dec);
    }
    return 1;
}

int main(void) {
    jxl_context *ctx = NULL;
    jxl_decoder *dec = NULL;
    jxl_decoder_info info;

    JXL_TEST_ASSERT_EQ(jxl_context_create(NULL, &ctx), JXL_OK);
    JXL_TEST_ASSERT_EQ(jxl_decoder_create(ctx, NULL, &dec), JXL_OK);
    JXL_TEST_ASSERT_EQ(jxl_decoder_get_info(dec, &info), JXL_NEED_MORE_DATA);
    JXL_TEST_ASSERT_EQ(jxl_decoder_get_info(NULL, &info), JXL_ERROR_INVALID_INPUT);
    jxl_decoder_destroy(ctx, dec);

    memset(&info, 0, sizeof(info));
    if (!load_info(ctx, JXL_C_FIXTURES_DIR, "grayalpha", &dec, &info)) {
        jxl_context_destroy(ctx);
        return 1;
    }
    if (info.width != 32 || info.height != 32 || info.owidth != 32 || info.oheight != 32 ||
        info.orientation != 1 || info.have_alpha != 1 ||
        info.alpha_premultiplied != 0 || info.sample_type != JXL_SAMPLE_UINT ||
        info.bits_per_sample != 8 || info.exponent_bits != 0 || info.have_icc != 0 ||
        info.xyb_encoded != 0 || info.color.color_space != JXL_COLOR_SPACE_GRAY ||
        info.color.transfer_function != JXL_TRANSFER_FUNCTION_SRGB || info.have_intrinsic_size != 0) {
        fprintf(stderr, "grayalpha info mismatch\n");
        jxl_decoder_destroy(ctx, dec);
        jxl_context_destroy(ctx);
        return 1;
    }
    jxl_decoder_destroy(ctx, dec);

    memset(&info, 0, sizeof(info));
    if (!load_info(ctx, JXL_C_FIXTURES_DIR, "starrail_jpegli_xyb", &dec, &info)) {
        jxl_context_destroy(ctx);
        return 1;
    }
    if (info.width != 2560 || info.height != 1440 || info.owidth != 2560 || info.oheight != 1440 ||
        info.orientation != 1 || info.have_alpha != 0 ||
        info.sample_type != JXL_SAMPLE_UINT || info.have_icc != 1 || info.icc == NULL ||
        info.icc_len == 0 || info.color.color_space != JXL_COLOR_SPACE_RGB) {
        fprintf(stderr, "starrail info mismatch icc_len=%zu color=%d\n", info.icc_len,
                info.color.color_space);
        jxl_decoder_destroy(ctx, dec);
        jxl_context_destroy(ctx);
        return 1;
    }
    jxl_decoder_destroy(ctx, dec);

    memset(&info, 0, sizeof(info));
    if (!load_info(ctx, JXL_C_CONFORMANCE_DIR, "bench_oriented_brg", &dec, &info)) {
        jxl_context_destroy(ctx);
        return 1;
    }
    if (info.orientation < 5u || info.orientation > 8u || info.owidth == 0 || info.oheight == 0 ||
        info.owidth == info.oheight) {
        fprintf(stderr, "bench_oriented_brg stored %ux%u display %ux%u orient %u\n", info.owidth,
                info.oheight, info.width, info.height, info.orientation);
        jxl_decoder_destroy(ctx, dec);
        jxl_context_destroy(ctx);
        return 1;
    }
    jxl_decoder_destroy(ctx, dec);

    jxl_context_destroy(ctx);
    printf("test_decoder_info: ok\n");
    return 0;
}
