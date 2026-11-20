/*********************
 *      INCLUDES
 *********************/
#include "app_globle_config.h"

#if CONFIG_LV_PORT_LIBQOI

#include <string.h>

#include "lv_port_libqoi.h"

#include "lvgl.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_image_decoder_private.h"
#endif

#include "libqoi/qoi.h"

#include "lv_port_utils.h"

/* ak_platform_app.h removed - not used in this file */
#include "bitmap.h"

/*********************
 *      DEFINES
 *********************/
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#define DECODER_NAME    "QOI"

#define image_cache_draw_buf_handlers &(LV_GLOBAL_DEFAULT()->image_cache_draw_buf_handlers)
#endif

#define QOI_HEADER_SIZE     14

/**********************
 *    EXTERN
 **********************/
extern lv_result_t libqoi_get_info(const void *data, int size, qoi_desc *desc);
extern lv_result_t lv_port_qoi_decode(const void *data, int size, qoi_desc *desc, uint8_t *pixels);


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

static lv_color_format_t get_color_format_by_channels(int channels);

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
 * Register the QOI decoder functions in LVGL
 */
void lv_port_libqoi_init(void)
{
    lv_image_decoder_t *dec = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(dec, decoder_info);
    lv_image_decoder_set_open_cb(dec, decoder_open);
    lv_image_decoder_set_close_cb(dec, decoder_close);
}

void lv_port_libqoi_deinit(void)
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
 * Get info about an QOI image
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
    LV_UNUSED(decoder); /*Unused*/

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_image_src_t src_type = dsc->src_type;                        /*Get the source type*/
#else
    lv_image_src_t src_type = lv_image_src_get_type(src);          /*Get the source type*/
#endif

    const unsigned char *data = NULL;
    lv_result_t ret = LV_RESULT_INVALID;

    if (src_type == LV_IMAGE_SRC_FILE)
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        const char * fn = dsc->src;
#else
        const char * fn = src;
#endif

        if ((lv_strcmp(lv_fs_get_ext(fn), "qoi") == 0) || (lv_strcmp(lv_fs_get_ext(fn), "QOI") == 0))
        {
            lv_fs_res_t res;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
            lv_fs_file_t *fp = &dsc->file;
#else
            lv_fs_file_t f;
            lv_fs_file_t *fp = &f;

            res = lv_fs_open(fp, fn, LV_FS_MODE_RD);
            if (res != LV_FS_RES_OK) 
                return LV_RESULT_INVALID;
#endif

            uint32_t rl = 0;
            uint8_t raw[QOI_HEADER_SIZE] = {0};

            /* read image information */
            res = lv_fs_read(fp, raw, QOI_HEADER_SIZE, &rl);
            lv_fs_close(fp);
            if ((LV_FS_RES_OK != res) || (rl < QOI_HEADER_SIZE))
            {
                LV_LOG_ERROR("[libqoi] read end, get image information failed\n");
                return LV_RESULT_INVALID;
            }

            data = (const unsigned char *)(&(raw[0]));
        }
    }
    /*If it's a QOI file in a  C array...*/
    else if(src_type == LV_IMAGE_SRC_VARIABLE)
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        const lv_image_dsc_t * image_dsc = dsc->src;
#else
        const lv_image_dsc_t * image_dsc = src;
#endif

        if (image_dsc->data_size < QOI_HEADER_SIZE)
            return LV_RESULT_INVALID;

        data = image_dsc->data;
    }

    if (NULL == data)
        return LV_RESULT_INVALID;

    qoi_desc desc = {0};
    ret = libqoi_get_info(data, QOI_HEADER_SIZE, &desc);
    if (LV_RESULT_OK != ret)
        return LV_RESULT_INVALID;

    header->cf = get_color_format_by_channels(desc.channels);
    header->w = desc.width;
    header->h = desc.height;
    header->stride = (uint32_t)((float)header->w * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT_ARGB8888));

    return LV_RESULT_OK;
}

/**
 * Open a QOI image and return the decided image
 * @param decoder pointer to the decoder where this function belongs
 * @param dsc pointer to a descriptor which describes this decoding session
 * @return LV_RESULT_OK: no error; LV_RESULT_INVALID: can't get the info
 */
static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder);

    uint32_t length = 0;
    const unsigned char *data = NULL;

    if (dsc->src_type == LV_IMAGE_SRC_FILE)
    {
        const char * fn = dsc->src;

        /*Check the extension*/
        if ((lv_strcmp(lv_fs_get_ext(fn), "qoi") != 0) \
            && (lv_strcmp(lv_fs_get_ext(fn), "QOI") != 0))
            return LV_RESULT_INVALID;

        lv_fs_file_t f;
        lv_fs_res_t res;

        res = lv_fs_open(&f, fn, LV_FS_MODE_RD);
        if (LV_FS_RES_OK != res)
            return LV_RESULT_INVALID;

        uint32_t rn = 0;

        lv_fs_seek(&f, 0, LV_FS_SEEK_END);
        lv_fs_tell(&f, &length);

        if (length < QOI_HEADER_SIZE)
        {
            lv_fs_close(&f);
            return LV_RESULT_INVALID;
        }

        data = (const unsigned char *)lv_malloc(length);
        if (data == NULL)
        {
            LV_LOG_ERROR("[libqoi]malloc failed\n");
            lv_fs_close(&f);
            return LV_RESULT_INVALID;
        }

        memset((void *)data, 0, length);

        lv_fs_seek(&f, 0, LV_FS_SEEK_SET);
        res = lv_fs_read(&f, (void *)data, length, &rn);
        lv_fs_close(&f);
        if ((res != LV_FS_RES_OK) || (rn != length))
        {
            LV_LOG_ERROR("[libqoi] read file failed\n");
            lv_free((void *)data);
            return LV_RESULT_INVALID;
        }
    }
    else if (dsc->src_type == LV_IMAGE_SRC_VARIABLE)
    {
        const lv_image_dsc_t * image_dsc = dsc->src;
        if (image_dsc->data_size < QOI_HEADER_SIZE)
            return LV_RESULT_INVALID;

        data = (const unsigned char *)(image_dsc->data);
        length = image_dsc->data_size;
    }
    else
        return LV_RESULT_INVALID;

    if (NULL == data)
        return LV_RESULT_INVALID;

    qoi_desc desc = {0};

    lv_result_t ret = LV_RESULT_INVALID;

    ret = libqoi_get_info(data, length, &desc);
    if (LV_RESULT_OK != ret)
        return LV_RESULT_INVALID;

    LV_LOG_INFO("image width: %d, image height: %d\n", desc.width, desc.height);

    lv_color_format_t cf = 0;
    cf = get_color_format_by_channels(desc.channels);
    lv_draw_buf_t *decoded = lv_draw_buf_create(desc.width, desc.height, cf, desc.width * desc.channels);

    ret = lv_port_qoi_decode(data, length, &desc, decoded->data);
    if (LV_RESULT_OK != ret)
    {
        LV_LOG_ERROR(" [libqoi]failed to decode");

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
        LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
#else
        lv_draw_buf_destroy(decoded);
#endif

        return LV_RESULT_INVALID;
    }

    lv_free((void *)data);

    lv_draw_buf_t * adjusted = lv_image_decoder_post_process(dsc, decoded);
    if(adjusted == NULL) {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
        LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
#else
        lv_draw_buf_destroy(decoded);
#endif
        return LV_RESULT_INVALID;
    }

    /*The adjusted draw buffer is newly allocated.*/
    if(adjusted != decoded) {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
#else
        lv_draw_buf_destroy(decoded);
#endif
        decoded = adjusted;
    }

    dsc->decoded = decoded;

    if (dsc->args.no_cache)
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
#endif
        return LV_RESULT_OK;
    }

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    /*If the image cache is disabled, just return the decoded image*/
    if(!lv_image_cache_is_enabled()) {
        LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
        return LV_RESULT_OK;
    }
#endif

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
        {
            LV_LOG_ERROR("[libqoi] failed to caching\n");

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
            lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
            LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
#endif
        }
    }
#endif

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    LV_PROFILER_DECODER_END_TAG("lv_port_libqoi_decoder_open");
#endif

    return LV_RESULT_OK;     /*The image is fully decoded. Return with its pointer*/
}

/**
 * Free the allocated resources
 * @param decoder pointer to the decoder where this function belongs
 * @param dsc pointer to a descriptor which describes this decoding session
 */
static void decoder_close(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder); /*Unused*/

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    if (dsc->args.no_cache || !lv_image_cache_is_enabled() || (NULL == dsc->cache_entry))
        lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, (lv_draw_buf_t *)dsc->decoded);
#else
    if(dsc->args.no_cache || LV_CACHE_DEF_SIZE == 0 || (NULL == dsc->cache_entry))
        lv_draw_buf_destroy((lv_draw_buf_t *)dsc->decoded);
    else
        if (NULL != dsc->cache_entry)
            lv_cache_release(dsc->cache, dsc->cache_entry, NULL);
#endif
}

static lv_color_format_t get_color_format_by_channels(int channels)
{
    lv_color_format_t cf = 0;
    switch (channels)
    {
        case 2:
            cf = LV_COLOR_FORMAT_RGB565;
            break;
        case 3:
            cf = LV_COLOR_FORMAT_RGB888;
            break;
        case 4:
            cf = LV_COLOR_FORMAT_ARGB8888;
            break;
    }

    return cf;
}

#endif /* #ifdef CONFIG_LV_PORT_LIBQOI */