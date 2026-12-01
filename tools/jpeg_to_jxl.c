// SPDX-License-Identifier: MIT OR Apache-2.0
/*
 * Recompress a JPEG to JPEG XL and keep the original bitstream in a jbrd box.
 *
 *   jpeg_to_jxl [--no-jbrd] input.jpg output.jxl [effort]
 *
 * effort is 1 (fastest) through 10 (slowest). The default is 7.
 * --no-jbrd omits the JPEG reconstruction box. The default keeps it.
 */

#include <jxl/context.h>
#include <jxl/encode.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int read_file(const char *path, uint8_t **out, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    long sz;
    uint8_t *buf;
    if (f == NULL) {
        fprintf(stderr, "open %s: %s\n", path, strerror(errno));
        return 0;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return 0;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return 0;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return 0;
    }
    buf = (uint8_t *)malloc((size_t)sz);
    if (buf == NULL) {
        fclose(f);
        return 0;
    }
    if (sz > 0 && fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "read %s: %s\n", path, strerror(errno));
        free(buf);
        fclose(f);
        return 0;
    }
    fclose(f);
    *out = buf;
    *out_len = (size_t)sz;
    return 1;
}

static int write_file(const char *path, const uint8_t *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        fprintf(stderr, "open %s: %s\n", path, strerror(errno));
        return 0;
    }
    if (len > 0 && fwrite(data, 1, len, f) != len) {
        fprintf(stderr, "write %s: %s\n", path, strerror(errno));
        fclose(f);
        return 0;
    }
    if (fclose(f) != 0) {
        fprintf(stderr, "close %s: %s\n", path, strerror(errno));
        return 0;
    }
    return 1;
}

static int parse_effort(const char *text, int *effort) {
    char *end = NULL;
    long value;
    errno = 0;
    value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < 1 || value > 10) {
        fprintf(stderr, "effort must be an integer from 1 to 10\n");
        return 0;
    }
    *effort = (int)value;
    return 1;
}

static int encode_jpeg(const uint8_t *jpeg, size_t jpeg_len, int effort, int store_jbrd,
                       uint8_t **out, size_t *out_len) {
    jxl_context *ctx = NULL;
    jxl_encoder *enc = NULL;
    jxl_encoder_frame_settings *settings;
    uint8_t *buf;
    uint8_t *next;
    size_t cap;
    size_t avail;
    jxl_status_t st;

    if (jxl_context_create(NULL, &ctx) != JXL_OK) {
        fprintf(stderr, "context: out of memory\n");
        return 0;
    }
    enc = jxl_encoder_create(ctx);
    if (enc == NULL) {
        fprintf(stderr, "encoder: out of memory\n");
        jxl_context_destroy(ctx);
        return 0;
    }
    if (jxl_encoder_use_container(enc, JXL_TRUE) != JXL_OK ||
        (store_jbrd && jxl_encoder_store_jpeg_metadata(enc, JXL_TRUE) != JXL_OK)) {
        fprintf(stderr, "encoder setup: %s\n", jxl_status_string(jxl_encoder_get_error(enc)));
        jxl_encoder_destroy(enc);
        jxl_context_destroy(ctx);
        return 0;
    }
    settings = jxl_encoder_frame_settings_create(enc, NULL);
    if (settings == NULL ||
        jxl_encoder_frame_settings_set_option(settings, JXL_ENCODER_FRAME_SETTING_EFFORT, effort) !=
            JXL_OK ||
        jxl_encoder_add_jpeg_frame(settings, jpeg, jpeg_len) != JXL_OK) {
        fprintf(stderr, "encode: %s\n", jxl_status_string(jxl_encoder_get_error(enc)));
        jxl_encoder_destroy(enc);
        jxl_context_destroy(ctx);
        return 0;
    }
    jxl_encoder_close_input(enc);

    cap = jpeg_len + 65536u;
    if (cap < 65536u) {
        cap = 65536u;
    }
    buf = (uint8_t *)malloc(cap);
    if (buf == NULL) {
        jxl_encoder_destroy(enc);
        jxl_context_destroy(ctx);
        return 0;
    }
    next = buf;
    avail = cap;
    while ((st = jxl_encoder_process_output(enc, &next, &avail)) == JXL_NEED_MORE_OUTPUT) {
        size_t used = (size_t)(next - buf);
        uint8_t *grown;
        cap *= 2;
        grown = (uint8_t *)realloc(buf, cap);
        if (grown == NULL) {
            free(buf);
            jxl_encoder_destroy(enc);
            jxl_context_destroy(ctx);
            return 0;
        }
        buf = grown;
        next = buf + used;
        avail = cap - used;
    }
    if (st != JXL_OK) {
        fprintf(stderr, "encode: %s\n", jxl_status_string(jxl_encoder_get_error(enc)));
        free(buf);
        jxl_encoder_destroy(enc);
        jxl_context_destroy(ctx);
        return 0;
    }
    *out = buf;
    *out_len = (size_t)(next - buf);
    jxl_encoder_destroy(enc);
    jxl_context_destroy(ctx);
    return 1;
}

int main(int argc, char **argv) {
    const char *paths[3];
    int npaths = 0;
    int store_jbrd = 1;
    int effort = 7;
    int i;
    uint8_t *jpeg = NULL;
    uint8_t *jxl = NULL;
    size_t jpeg_len = 0;
    size_t jxl_len = 0;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--no-jbrd") == 0) {
            store_jbrd = 0;
            continue;
        }
        if (npaths >= 3) {
            fprintf(stderr, "usage: jpeg_to_jxl [--no-jbrd] input.jpg output.jxl [effort]\n");
            return 1;
        }
        paths[npaths++] = argv[i];
    }
    if (npaths < 2 || npaths > 3) {
        fprintf(stderr, "usage: jpeg_to_jxl [--no-jbrd] input.jpg output.jxl [effort]\n");
        return 1;
    }
    if (npaths == 3 && !parse_effort(paths[2], &effort)) {
        return 1;
    }
    if (!read_file(paths[0], &jpeg, &jpeg_len)) {
        return 1;
    }
    if (!encode_jpeg(jpeg, jpeg_len, effort, store_jbrd, &jxl, &jxl_len)) {
        free(jpeg);
        return 1;
    }
    free(jpeg);
    if (!write_file(paths[1], jxl, jxl_len)) {
        free(jxl);
        return 1;
    }
    fprintf(stderr, "jpeg_to_jxl: %zu bytes -> %zu bytes (effort %d, %s)\n", jpeg_len, jxl_len,
            effort, store_jbrd ? "jbrd" : "no jbrd");
    free(jxl);
    return 0;
}
