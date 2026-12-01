// SPDX-License-Identifier: MIT OR Apache-2.0
/*
 * Losslessly encode a PNM or PAM image as JPEG XL.
 *
 * Accepts P5 (gray), P6 (RGB), and P7 with TUPLTYPE
 * GRAYSCALE, GRAYSCALE_ALPHA, RGB, RGB_ALPHA,
 * BLACKANDWHITE, BLACKANDWHITE_ALPHA, CMYK, or CMYK_ALPHA.
 * Samples wider than 8 bits are big-endian, as in PAM.
 *
 * Usage: pnm_to_jxl input.pnm output.jxl [effort]
 * effort is 0..127 and defaults to 2.
 */

#include <jxl/simple_lossless.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint8_t *pos;
    const uint8_t *end;
} pnm_parser;

typedef struct {
    size_t xsize;
    size_t ysize;
    int is_gray;
    int is_cmyk;
    int has_alpha;
    size_t bits_per_sample;
} pnm_header;

static int pnm_is_digit(uint8_t c) { return '0' <= c && c <= '9'; }
static int pnm_is_linebreak(uint8_t c) { return c == '\r' || c == '\n'; }
static int pnm_is_whitespace(uint8_t c) {
    return pnm_is_linebreak(c) || c == '\t' || c == ' ';
}

static int pnm_error(const char *message) {
    fprintf(stderr, "pnm_to_jxl: %s\n", message);
    return 0;
}

static size_t pnm_floor_log2(uint32_t value) {
    size_t bits = 0;
    while (value > 1) {
        value >>= 1;
        bits++;
    }
    return bits;
}

static int pnm_parse_unsigned(pnm_parser *p, size_t *number) {
    if (p->pos == p->end) return pnm_error("reached end before number");
    if (!pnm_is_digit(*p->pos)) return pnm_error("expected unsigned number");
    *number = 0;
    while (p->pos < p->end && *p->pos >= '0' && *p->pos <= '9') {
        *number *= 10;
        *number += (size_t)(*p->pos - '0');
        ++p->pos;
    }
    return 1;
}

static int pnm_skip_whitespace(pnm_parser *p) {
    if (p->pos == p->end) return pnm_error("reached end before whitespace");
    if (!pnm_is_whitespace(*p->pos) && *p->pos != '#')
        return pnm_error("expected whitespace or comment");
    while (p->pos < p->end && pnm_is_whitespace(*p->pos)) ++p->pos;
    while (p->pos != p->end && *p->pos == '#') {
        while (p->pos != p->end && !pnm_is_linebreak(*p->pos)) ++p->pos;
        while (p->pos != p->end && pnm_is_linebreak(*p->pos)) p->pos++;
    }
    while (p->pos < p->end && pnm_is_whitespace(*p->pos)) ++p->pos;
    return 1;
}

static int pnm_skip_single_whitespace(pnm_parser *p) {
    if (p->pos == p->end) return pnm_error("reached end before whitespace");
    if (!pnm_is_whitespace(*p->pos)) return pnm_error("expected whitespace");
    ++p->pos;
    return 1;
}

static int pnm_match_string(pnm_parser *p, const char *keyword) {
    const uint8_t *ppos = p->pos;
    const uint8_t *kw = (const uint8_t *)keyword;
    while (*kw) {
        if (ppos >= p->end) return pnm_error("unexpected end of input");
        if (*kw != *ppos) return 0;
        ppos++;
        kw++;
    }
    p->pos = ppos;
    return pnm_skip_whitespace(p);
}

static int pnm_parse_header_pnm(pnm_parser *p, pnm_header *header, const uint8_t **pos);
static int pnm_parse_header_pam(pnm_parser *p, pnm_header *header, const uint8_t **pos);

static int pnm_parse_header(pnm_parser *p, pnm_header *header, const uint8_t **pos) {
    uint8_t type;
    if (p->end - p->pos < 2 || p->pos[0] != 'P') return pnm_error("not a PNM file");
    type = p->pos[1];
    p->pos += 2;
    switch (type) {
    case '5':
        header->is_gray = 1;
        return pnm_parse_header_pnm(p, header, pos);
    case '6':
        return pnm_parse_header_pnm(p, header, pos);
    case '7':
        return pnm_parse_header_pam(p, header, pos);
    default:
        return pnm_error("unsupported PNM type");
    }
}

static int pnm_parse_header_pam(pnm_parser *p, pnm_header *header, const uint8_t **pos) {
    size_t num_channels = 3;
    size_t max_val = 255;
    size_t expect;
    while (!pnm_match_string(p, "ENDHDR")) {
        if (!pnm_skip_whitespace(p)) return 0;
        if (pnm_match_string(p, "WIDTH")) {
            if (!pnm_parse_unsigned(p, &header->xsize)) return 0;
        } else if (pnm_match_string(p, "HEIGHT")) {
            if (!pnm_parse_unsigned(p, &header->ysize)) return 0;
        } else if (pnm_match_string(p, "DEPTH")) {
            if (!pnm_parse_unsigned(p, &num_channels)) return 0;
        } else if (pnm_match_string(p, "MAXVAL")) {
            if (!pnm_parse_unsigned(p, &max_val)) return 0;
        } else if (pnm_match_string(p, "TUPLTYPE")) {
            if (pnm_match_string(p, "CMYK_ALPHA")) {
                header->is_cmyk = 1;
                header->has_alpha = 1;
            } else if (pnm_match_string(p, "CMYK")) {
                header->is_cmyk = 1;
            } else if (pnm_match_string(p, "RGB_ALPHA")) {
                header->has_alpha = 1;
            } else if (pnm_match_string(p, "RGB")) {
            } else if (pnm_match_string(p, "GRAYSCALE_ALPHA")) {
                header->has_alpha = 1;
                header->is_gray = 1;
            } else if (pnm_match_string(p, "GRAYSCALE")) {
                header->is_gray = 1;
            } else if (pnm_match_string(p, "BLACKANDWHITE_ALPHA")) {
                header->has_alpha = 1;
                header->is_gray = 1;
                max_val = 1;
            } else if (pnm_match_string(p, "BLACKANDWHITE")) {
                header->is_gray = 1;
                max_val = 1;
            } else {
                return pnm_error("unknown TUPLTYPE");
            }
        } else {
            return pnm_error("unknown PAM header keyword");
        }
    }
    if (header->is_cmyk) expect = header->has_alpha ? 5u : 4u;
    else expect = (header->is_gray ? 1u : 3u) + (header->has_alpha ? 1u : 0u);
    if (num_channels != expect) return pnm_error("DEPTH does not match TUPLTYPE");
    if (max_val == 0 || max_val >= 65536) return pnm_error("bad MAXVAL");
    header->bits_per_sample = pnm_floor_log2((uint32_t)(max_val + 1));
    *pos = p->pos;
    return 1;
}

static int pnm_parse_header_pnm(pnm_parser *p, pnm_header *header, const uint8_t **pos) {
    size_t max_val;
    if (!pnm_skip_whitespace(p)) return 0;
    if (!pnm_parse_unsigned(p, &header->xsize)) return 0;
    if (!pnm_skip_whitespace(p)) return 0;
    if (!pnm_parse_unsigned(p, &header->ysize)) return 0;
    if (!pnm_skip_whitespace(p)) return 0;
    if (!pnm_parse_unsigned(p, &max_val)) return 0;
    if (max_val == 0 || max_val >= 65536) return pnm_error("bad MaxVal");
    header->bits_per_sample = pnm_floor_log2((uint32_t)(max_val + 1));
    if (!pnm_skip_single_whitespace(p)) return 0;
    *pos = p->pos;
    return 1;
}

static int load_file(const char *filename, unsigned char **out, size_t *outsize) {
    FILE *file = fopen(filename, "rb");
    size_t readsize;
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return 0;
    }
    *outsize = (size_t)ftell(file);
    if (*outsize == LONG_MAX || *outsize < 9 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    *out = (unsigned char *)malloc(*outsize);
    if (!*out) {
        fclose(file);
        return 0;
    }
    readsize = fread(*out, 1, *outsize, file);
    fclose(file);
    return readsize == *outsize;
}

static int load_pnm(const char *filename, uint8_t **buffer, size_t *w, size_t *h,
                    size_t *nb_chans, size_t *bitdepth, int *cmyk) {
    unsigned char *in_file = NULL;
    size_t in_size = 0;
    pnm_parser parser;
    pnm_header header;
    const uint8_t *pos = NULL;
    size_t remaining, buffer_size;

    memset(&header, 0, sizeof(header));
    if (!load_file(filename, &in_file, &in_size)) return pnm_error("could not read input file");
    parser.pos = in_file;
    parser.end = in_file + in_size;
    if (!pnm_parse_header(&parser, &header, &pos)) {
        free(in_file);
        return 0;
    }
    if (header.xsize == 0 || header.ysize == 0 || header.bits_per_sample == 0 ||
        header.bits_per_sample > 16) {
        free(in_file);
        return pnm_error("unsupported dimensions or bit depth");
    }
    *w = header.xsize;
    *h = header.ysize;
    *bitdepth = header.bits_per_sample;
    *cmyk = header.is_cmyk;
    if (header.is_cmyk) *nb_chans = header.has_alpha ? 5u : 4u;
    else *nb_chans = (header.is_gray ? 1u : 3u) + (header.has_alpha ? 1u : 0u);
    remaining = (size_t)(in_file + in_size - pos);
    buffer_size = *w * *h * *nb_chans * (*bitdepth > 8 ? 2 : 1);
    if (remaining < buffer_size) {
        free(in_file);
        return pnm_error("file is shorter than its header");
    }
    *buffer = (uint8_t *)malloc(buffer_size);
    if (!*buffer) {
        free(in_file);
        return pnm_error("out of memory");
    }
    memcpy(*buffer, pos, buffer_size);
    free(in_file);
    return 1;
}

int main(int argc, char **argv) {
    const char *in_path;
    const char *out_path;
    int effort;
    int cmyk = 0;
    jxl_context *ctx = NULL;
    jxl_simple_lossless_image_desc desc;
    uint8_t *image = NULL;
    uint8_t *encoded = NULL;
    size_t nb_chans = 0, bitdepth = 0, width = 0, height = 0, stride, encoded_len = 0;
    jxl_status_t status;
    FILE *out_file;

    if (argc < 3 || argc > 4) {
        fprintf(stderr, "Usage: %s input.pnm output.jxl [effort]\n", argv[0]);
        return 1;
    }
    in_path = argv[1];
    out_path = argv[2];
    effort = argc == 4 ? atoi(argv[3]) : 2;
    if (effort < 0 || effort > 127) {
        fprintf(stderr, "pnm_to_jxl: effort must be 0..127\n");
        return 1;
    }
    if (!load_pnm(in_path, &image, &width, &height, &nb_chans, &bitdepth, &cmyk)) return 1;

    status = jxl_context_create(NULL, &ctx);
    if (status != JXL_OK) {
        fprintf(stderr, "pnm_to_jxl: %s\n", jxl_status_string(status));
        free(image);
        return 1;
    }
    memset(&desc, 0, sizeof(desc));
    desc.width = (uint32_t)width;
    desc.height = (uint32_t)height;
    desc.num_channels = (uint32_t)nb_chans;
    desc.bits_per_sample = (uint32_t)bitdepth;
    desc.big_endian = 1;
    desc.effort = effort;
    desc.cmyk = cmyk;
    stride = width * nb_chans * (bitdepth > 8 ? 2 : 1);
    status = jxl_simple_lossless_encode(ctx, &desc, image, stride, &encoded, &encoded_len);
    free(image);
    if (status != JXL_OK) {
        fprintf(stderr, "pnm_to_jxl: %s\n", jxl_status_string(status));
        jxl_context_destroy(ctx);
        return 1;
    }
    out_file = fopen(out_path, "wb");
    if (!out_file) {
        fprintf(stderr, "pnm_to_jxl: %s: %s\n", out_path, strerror(errno));
        jxl_free(ctx, encoded);
        jxl_context_destroy(ctx);
        return 1;
    }
    if (fwrite(encoded, 1, encoded_len, out_file) != encoded_len) {
        fprintf(stderr, "pnm_to_jxl: %s: %s\n", out_path, strerror(errno));
        fclose(out_file);
        jxl_free(ctx, encoded);
        jxl_context_destroy(ctx);
        return 1;
    }
    fclose(out_file);
    fprintf(stderr, "pnm_to_jxl: %zux%zu, %zu-bit, %zu channels%s -> %zu bytes (effort %d)\n",
            width, height, bitdepth, nb_chans, cmyk ? " (CMYK)" : "", encoded_len, effort);
    jxl_free(ctx, encoded);
    jxl_context_destroy(ctx);
    return 0;
}
