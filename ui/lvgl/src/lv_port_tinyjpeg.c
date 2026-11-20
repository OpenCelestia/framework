/**
 * @file lv_port_tinyjpeg.c
 *
 */

/*********************
 *      INCLUDES
 *********************/
#include "app_globle_config.h"

#if CONFIG_LV_PORT_TINYJPEG

#include "lv_port_tinyjpeg.h"

#include "lvgl.h"
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_image_decoder_private.h"
#endif

#include "tinyjpeg/tinyjpeg.h"
#include "tinyjpeg/tinyjpeg-internal.h"

/* ak_platform_app.h removed - not used in this file */
#include "bitmap.h"

#include "lv_port_utils.h"

/*********************
 *      DEFINES
 *********************/

#define DECODE_OUTPUT_FORMAT            TINYJPEG_FMT_BGR24
#define LV_COLOR_FORMAT                 LV_COLOR_FORMAT_RGB888


#define JPG_SIGNATURE_LENGTH            3

/**********************
 *    TYPEDEFS
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
static lv_result_t decoder_info(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc, lv_image_header_t * header);
#else
static lv_result_t decoder_info(lv_image_decoder_t * decoder, const void * src, lv_image_header_t * header);
#endif
static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc);
static void decoder_close(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc);

static int is_jpg(const uint8_t * raw_data, size_t len);

/**********************
 *  STATIC VARIABLES
 **********************/

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/

/**
 * Register the jpg decoder functions in LVGL
 */
void lv_port_tinyjpeg_init(void)
{
    lv_image_decoder_t *dec = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(dec, decoder_info);
    lv_image_decoder_set_open_cb(dec, decoder_open);
    lv_image_decoder_set_close_cb(dec, decoder_close);
}

void lv_port_tinyjpeg_deinit(void)
{
    lv_image_decoder_t * dec = NULL;
    while((dec = lv_image_decoder_get_next(dec)) != NULL) {
        if(dec->info_cb == decoder_info) {
            lv_image_decoder_delete(dec);
            break;
        }
    }
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

/**
 * Get info about an JPG image
 * @param decoder pointer to the decoder where this function belongs
 * @param src can be file name or pointer to a C array
 * @param header store the info here
 * @return LV_RESULT_OK: no error; LV_RESULT_INVALID: can't get the info
 */
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
static lv_result_t decoder_info(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc, lv_image_header_t * header)
#else
static lv_result_t decoder_info(lv_image_decoder_t * decoder, const void * src, lv_image_header_t * header)
#endif
{
    LV_UNUSED(decoder);

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    const void *src = dsc->src;
#endif

    lv_image_src_t src_type = lv_image_src_get_type(src);

    if (src_type == LV_IMAGE_SRC_VARIABLE)
    {
        const lv_image_dsc_t * img_dsc = src;
        uint8_t * raw_data = (uint8_t *)img_dsc->data;
        const uint32_t raw_data_size = img_dsc->data_size;

        if (is_jpg(raw_data, raw_data_size) == true)
        {
            header->cf = LV_COLOR_FORMAT;
            header->w = img_dsc->header.w;
            header->h = img_dsc->header.h;
            header->stride = (uint32_t)((float)header->w * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT));
            return LV_RESULT_OK;
        }
    }
    else if (src_type == LV_IMAGE_SRC_FILE)
    {
        const char * fn = src;
        if ((lv_strcmp(lv_fs_get_ext(fn), "jpg") == 0) || (lv_strcmp(lv_fs_get_ext(fn), "jpeg") == 0))
        {
            lv_fs_file_t f;
            lv_fs_res_t res;
            res = lv_fs_open(&f, fn, LV_FS_MODE_RD);
            if (res != LV_FS_RES_OK)
            {
                LV_LOG_ERROR("[tinyjpeg] failed to open %s\n", fn);
                return LV_RESULT_INVALID;
            }

            uint32_t rn = 0;
            uint8_t jpg_signature[JPG_SIGNATURE_LENGTH] = {0};

            res = lv_fs_read(&f, jpg_signature, JPG_SIGNATURE_LENGTH, &rn);
            if ((LV_FS_RES_OK != res) || (JPG_SIGNATURE_LENGTH != rn) || (is_jpg(jpg_signature, rn) != true))
            {
                lv_fs_close(&f);
                LV_LOG_ERROR("[tinyjpeg] error signature of jpeg\n");
                int i = 0;
                for (i=0; i<JPG_SIGNATURE_LENGTH; i++)
                    printf("0x%02x ", jpg_signature[i]);

                return LV_RESULT_INVALID;
            }

            int ret = -1;
            uint8_t *jpg_data = NULL;
            uint32_t length = 0;

            lv_fs_seek(&f, 0, LV_FS_SEEK_END);
            lv_fs_tell(&f, &length);

            jpg_data = (unsigned char *)lv_malloc(length);
            if (jpg_data == NULL)
            {
                LV_LOG_ERROR("[tinyjpeg] malloc failed\n");
                return LV_RESULT_INVALID;
            }

            memset(jpg_data, 0, length);

            lv_fs_seek(&f, 0, LV_FS_SEEK_SET);

            res = lv_fs_read(&f, jpg_data, length, &rn);
            lv_fs_close(&f);

            if ((res != LV_FS_RES_OK) || (rn != length))
            {
                LV_LOG_ERROR("[tinyjpeg] read file failed\n");
                lv_free((void *)jpg_data);
                return LV_RESULT_INVALID;
            }

            struct jdec_private *jdec = (struct jdec_private *)lv_malloc(sizeof(struct jdec_private));
            if (NULL == jdec)
            {
                lv_free((void *)jpg_data);
                LV_LOG_ERROR("[tinyjpeg] malloc jdec structure failed\n");
                return LV_RESULT_INVALID;
            }

            memset(jdec, 0, sizeof(struct jdec_private));

            ret = tinyjpeg_parse_header(jdec, jpg_data, length);
            if (ret < 0)
            {
                LV_LOG_ERROR("[tinyjpeg] error: %s", tinyjpeg_get_errorstring(jdec));
                lv_free((void *)jpg_data);
                lv_free((void *)jdec);
                return LV_RESULT_INVALID;
            }

            uint32_t width = 0;
            uint32_t height = 0;
            tinyjpeg_get_size(jdec, &width, &height);
            LV_LOG_INFO("[tinyjpeg] image width: %d, image height: %d\n", width, height);

            if ((width % 16) || (height % 16))
                return LV_RESULT_INVALID;

            header->cf = LV_COLOR_FORMAT;
            header->w = width;
            header->h = height;
            header->stride = (uint32_t)((float)header->w * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT));

            lv_free((void *)jpg_data);
            lv_free((void *)jdec);

            return LV_RESULT_OK;
        }
    }

    return LV_RESULT_INVALID;
}

/**
 * Open SJPG image and return the decided image
 * @param decoder pointer to the decoder where this function belongs
 * @param dsc pointer to a descriptor which describes this decoding session
 * @return LV_RESULT_OK: no error; LV_RESULT_INVALID: can't get the info
 */
static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder);

    unsigned int width = dsc->header.w;
    unsigned int height = dsc->header.h;

    if ((width % 16) || (height % 16))
        return LV_RESULT_INVALID;

    int ret = -1;
    uint8_t *jpg_data = NULL;
    int need_free = 0;
    uint32_t length = 0;

    if (dsc->src_type == LV_IMAGE_SRC_VARIABLE)
    {
        const lv_image_dsc_t * img_dsc = dsc->src;
        if (is_jpg(img_dsc->data, img_dsc->data_size) == true)
        {
            jpg_data = (uint8_t *)img_dsc->data;
            length = img_dsc->data_size;
        }
        else
            return LV_RESULT_INVALID;
    }
    else if (dsc->src_type == LV_IMAGE_SRC_FILE)
    {
        const char * fn = dsc->src;

        /*Check the extension*/
        if ((lv_strcmp(lv_fs_get_ext(fn), "jpg") != 0) \
            && (lv_strcmp(lv_fs_get_ext(fn), "jpeg") != 0))
            return LV_RESULT_INVALID;

        lv_fs_file_t f;
        lv_fs_res_t res;

        res = lv_fs_open(&f, fn, LV_FS_MODE_RD);
        if (LV_FS_RES_OK != res)
            return LV_RESULT_INVALID;

        uint32_t rn = 0;
        uint8_t jpg_signature[JPG_SIGNATURE_LENGTH] = {0};

        res = lv_fs_read(&f, jpg_signature, JPG_SIGNATURE_LENGTH, &rn);
        if ((LV_FS_RES_OK != res) || (is_jpg(jpg_signature, rn) != true))
        {
            lv_fs_close(&f);
            return LV_RESULT_INVALID;
        }

        lv_fs_seek(&f, 0, LV_FS_SEEK_END);
        lv_fs_tell(&f, &length);

        jpg_data = (unsigned char *)lv_malloc(length);
        if (jpg_data == NULL)
        {
            LV_LOG_ERROR("[tinyjpeg] malloc failed\n");
            return LV_RESULT_INVALID;
        }

        need_free = 1;

        memset(jpg_data, 0, length);

        lv_fs_seek(&f, 0, LV_FS_SEEK_SET);

        res = lv_fs_read(&f, jpg_data, length, &rn);
        lv_fs_close(&f);

        if ((res != LV_FS_RES_OK) || (rn != length))
        {
            LV_LOG_ERROR("[tinyjpeg] read file failed\n");
            lv_free((void *)jpg_data);
            return LV_RESULT_INVALID;
        }
    }
    else
        return LV_RESULT_INVALID;

    struct jdec_private *jdec = (struct jdec_private *)lv_malloc(sizeof(struct jdec_private));
    if (NULL == jdec)
    {
        if (need_free && (NULL != jpg_data))
            lv_free((void *)jpg_data);

        LV_LOG_ERROR("[tinyjpeg] malloc jdec structure failed\n");
        return LV_RESULT_INVALID;
    }

    memset(jdec, 0, sizeof(struct jdec_private));

    ret = tinyjpeg_parse_header(jdec, jpg_data, length);
    if (ret < 0)
    {
        LV_LOG_ERROR("[tinyjpeg] error: %s", tinyjpeg_get_errorstring(jdec));

        if (need_free && (NULL != jpg_data))
            lv_free((void *)jpg_data);

        lv_free((void *)jdec);
        return LV_RESULT_INVALID;
    }

    tinyjpeg_get_size(jdec, &width, &height);
    LV_LOG_INFO("[tinyjpeg] image width: %d, image height: %d\n", width, height);

    uint8_t *components[3] = {NULL};

    uint32_t stride = (uint32_t)((float)width * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT));
    lv_draw_buf_t *decoded = lv_draw_buf_create(width, height, LV_COLOR_FORMAT, stride);
    components[0] = decoded->data;

    tinyjpeg_set_components(jdec, components, 1);

    ret = tinyjpeg_decode(jdec, DECODE_OUTPUT_FORMAT);

    if (need_free && (NULL != jpg_data))
        lv_free((void *)jpg_data);

    if (ret < 0)
    {
        lv_draw_buf_destroy(decoded);

        lv_free((void *)jdec);
        LV_LOG_ERROR("[tinyjpeg] error: %s", tinyjpeg_get_errorstring(jdec));
        return LV_RESULT_INVALID;
    }

    lv_free((void *)jdec);

    lv_draw_buf_t * adjusted = lv_image_decoder_post_process(dsc, decoded);
    if(adjusted == NULL) {
        lv_draw_buf_destroy(decoded);
        return LV_RESULT_INVALID;
    }

    /*The adjusted draw buffer is newly allocated.*/
    if(adjusted != decoded) {
        lv_draw_buf_destroy(decoded);
        decoded = adjusted;
    }

    dsc->decoded = decoded;

    if(dsc->args.no_cache)
        return LV_RESULT_OK;

#if LV_CACHE_DEF_SIZE > 0
    if (decoded->data_size <= LV_CACHE_DEF_SIZE)
    {
        lv_image_cache_data_t search_key;
        search_key.src_type = dsc->src_type;
        search_key.src = dsc->src;
        search_key.slot.size = decoded->data_size;

        lv_cache_entry_t * entry = lv_image_decoder_add_to_cache(decoder, &search_key, decoded, NULL);

        if(entry != NULL)
            dsc->cache_entry = entry;
        else
            LV_LOG_ERROR("failed to caching\n");
    }
#endif

    return LV_RESULT_OK; /*The image is fully decoded. Return with its pointer*/
}

/**
 * Free the allocated resources
 * @param decoder pointer to the decoder where this function belongs
 * @param dsc pointer to a descriptor which describes this decoding session
 */
static void decoder_close(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder);

    if(dsc->args.no_cache || LV_CACHE_DEF_SIZE == 0 || (NULL == dsc->cache_entry))
        lv_draw_buf_destroy((lv_draw_buf_t *)dsc->decoded);
    else
        if (NULL != dsc->cache_entry)
            lv_cache_release(dsc->cache, dsc->cache_entry, NULL);
}

    static int is_jpg(const uint8_t * raw_data, size_t len)
    {
        const uint8_t jpg_signature[JPG_SIGNATURE_LENGTH] = {0xFF, 0xD8, 0xFF};

        if(len < sizeof(jpg_signature))
            return false;

        return (memcmp(jpg_signature, raw_data, sizeof(jpg_signature)) == 0);
    }

#endif /* #ifdef CONFIG_LV_PORT_TINYJPEG */