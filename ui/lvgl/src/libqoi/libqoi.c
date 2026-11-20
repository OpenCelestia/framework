#include "app_globle_config.h"

#if CONFIG_LV_PORT_LIBQOI

#include "qoi.h"

#include <stdlib.h>
#include <string.h>

#include "lvgl.h"

#ifndef QOI_ZEROARR
    #define QOI_ZEROARR(a) memset((a),0,sizeof(a))
#endif

#define QOI_OP_INDEX  0x00 /* 00xxxxxx */
#define QOI_OP_DIFF   0x40 /* 01xxxxxx */
#define QOI_OP_LUMA   0x80 /* 10xxxxxx */
#define QOI_OP_RUN    0xc0 /* 11xxxxxx */
#define QOI_OP_RGB    0xfe /* 11111110 */
#define QOI_OP_RGBA   0xff /* 11111111 */

#define QOI_MASK_2    0xc0 /* 11000000 */

#define QOI_COLOR_HASH(C) (C.rgba.r*3 + C.rgba.g*5 + C.rgba.b*7 + C.rgba.a*11)
#define QOI_MAGIC \
    (((unsigned int)'q') << 24 | ((unsigned int)'o') << 16 | \
     ((unsigned int)'i') <<  8 | ((unsigned int)'f'))
#define QOI_HEADER_SIZE 14

/* 2GB is the max file size that this implementation can safely handle. We guard
against anything larger than that, assuming the worst case with 5 bytes per
pixel, rounded down to a nice clean value. 400 million pixels ought to be
enough for anybody. */
#define QOI_PIXELS_MAX ((unsigned int)400000000)

typedef union {
    struct { unsigned char r, g, b, a; } rgba;
    unsigned int v;
} qoi_rgba_t;

static const unsigned char qoi_padding[8] = {0,0,0,0,0,0,0,1};

static unsigned int qoi_read_32(const unsigned char *bytes, int *p) {
    unsigned int a = bytes[(*p)++];
    unsigned int b = bytes[(*p)++];
    unsigned int c = bytes[(*p)++];
    unsigned int d = bytes[(*p)++];
    return a << 24 | b << 16 | c << 8 | d;
}

/**
 * @brief   Get information about a QOI image
 * @param   [IN]data: pointer to the image data
 * @param   [IN]size: size of image data
 * @param   [IN]desc: pointer to the struct of image information
 * @return  lv_result_t
 * @retval  LV_RESULT_OK: no error; LV_RESULT_INVALID: can't get the info
*/
lv_result_t libqoi_get_info(const void *data, int size, qoi_desc *desc)
{
    if ((NULL == data) || (size < QOI_HEADER_SIZE) || (NULL == desc))
        return LV_RESULT_INVALID;

    uint32_t magic = 0;

    int p = 0;
    const unsigned char *bytes = (const unsigned char *)data;

    /* image magic */
    magic = qoi_read_32(bytes, &p);

    /* image width and height */
    desc->width = qoi_read_32(bytes, &p);
    desc->height = qoi_read_32(bytes, &p);

    /* image channel and color space */
    desc->channels = bytes[p++];
    desc->colorspace = bytes[p++];

    if (desc->width == 0 || desc->height == 0 \
        || desc->channels < 3 || desc->channels > 4 \
        || desc->colorspace > 1 || magic != QOI_MAGIC \
        || desc->height >= QOI_PIXELS_MAX / desc->width)
    {
        return LV_RESULT_INVALID;
    }

    return LV_RESULT_OK;
}

/**
 * @brief   decode a QOI image into the buffer
 * @param   [IN]data: pointer to the image data
 * @param   [IN]size: size of image data
 * @param   [IN]desc: pointer to the struct of image information
 * @param   [IN]pixels: output buffer fir image decoding
 * @return  lv_result_t
 * @retval  LV_RESULT_OK: no error; LV_RESULT_INVALID: can't get the info
*/
lv_result_t lv_port_qoi_decode(const void *data, int size, qoi_desc *desc, uint8_t *pixels)
{
    const unsigned char *bytes;
    unsigned int header_magic;
    qoi_rgba_t index[64];
    qoi_rgba_t px;
    int px_len, chunks_len, px_pos;
    int p = 0, run = 0;

    if (data == NULL || pixels == NULL \
        || size < QOI_HEADER_SIZE + (int)sizeof(qoi_padding))
    {
        return LV_RESULT_INVALID;
    }

    bytes = (const unsigned char *)data;

    header_magic = qoi_read_32(bytes, &p);
    desc->width = qoi_read_32(bytes, &p);
    desc->height = qoi_read_32(bytes, &p);
    desc->channels = bytes[p++];
    desc->colorspace = bytes[p++];

    if (
        desc->width == 0 || desc->height == 0 ||
        desc->channels < 3 || desc->channels > 4 ||
        desc->colorspace > 1 ||
        header_magic != QOI_MAGIC ||
        desc->height >= QOI_PIXELS_MAX / desc->width
    ) {
        return LV_RESULT_INVALID;
    }

    int channels = desc->channels;

    px_len = desc->width * desc->height * channels;

    QOI_ZEROARR(index);
    px.rgba.r = 0;
    px.rgba.g = 0;
    px.rgba.b = 0;
    px.rgba.a = 255;

    chunks_len = size - (int)sizeof(qoi_padding);
    for (px_pos = 0; px_pos < px_len; px_pos += channels) {
        if (run > 0) {
            run--;
        }
        else if (p < chunks_len) {
            int b1 = bytes[p++];

            if (b1 == QOI_OP_RGB) {
                px.rgba.r = bytes[p++];
                px.rgba.g = bytes[p++];
                px.rgba.b = bytes[p++];
            }
            else if (b1 == QOI_OP_RGBA) {
                px.rgba.r = bytes[p++];
                px.rgba.g = bytes[p++];
                px.rgba.b = bytes[p++];
                px.rgba.a = bytes[p++];
            }
            else if ((b1 & QOI_MASK_2) == QOI_OP_INDEX) {
                px = index[b1];
            }
            else if ((b1 & QOI_MASK_2) == QOI_OP_DIFF) {
                px.rgba.r += ((b1 >> 4) & 0x03) - 2;
                px.rgba.g += ((b1 >> 2) & 0x03) - 2;
                px.rgba.b += ( b1       & 0x03) - 2;
            }
            else if ((b1 & QOI_MASK_2) == QOI_OP_LUMA) {
                int b2 = bytes[p++];
                int vg = (b1 & 0x3f) - 32;
                px.rgba.r += vg - 8 + ((b2 >> 4) & 0x0f);
                px.rgba.g += vg;
                px.rgba.b += vg - 8 +  (b2       & 0x0f);
            }
            else if ((b1 & QOI_MASK_2) == QOI_OP_RUN) {
                run = (b1 & 0x3f);
            }

            index[QOI_COLOR_HASH(px) % 64] = px;
        }

        pixels[px_pos + 0] = px.rgba.b;
        pixels[px_pos + 1] = px.rgba.g;
        pixels[px_pos + 2] = px.rgba.r;

        if (channels == 4) {
            pixels[px_pos + 3] = px.rgba.a;
        }
    }

    return LV_RESULT_OK;
}

#endif /* #ifdef CONFIG_LV_PORT_LIBQOI */