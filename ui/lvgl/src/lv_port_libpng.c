/*********************
 *      INCLUDES
 *********************/
#include "app_globle_config.h"

#if CONFIG_LV_PORT_LIBPNG

#include "lvgl.h"

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/draw/lv_image_decoder_private.h"
#include "src/core/lv_global.h"
#include <string.h>
#endif

#include "bitmap.h"

#include "lv_port_libpng.h"
#include "png.h"

#include "lv_port_utils.h"

/*********************
 *      DEFINES
 *********************/
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#define DECODER_NAME    "PNG"

#define image_cache_draw_buf_handlers &(LV_GLOBAL_DEFAULT()->image_cache_draw_buf_handlers)
#endif

#define PNG_HEADER_SIZE                 8

#define LV_COLOR_FORMAT                 LV_COLOR_FORMAT_ARGB8888

/**********************
 *      TYPEDEFS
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
static lv_draw_buf_t *decode_png_file(const char * filename);
static lv_draw_buf_t *decode_png_memory(const char *data, uint32_t data_size);
static int is_png(const uint8_t * data, size_t len);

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
 * Register the PNG decoder functions in LVGL
 */
void lv_port_libpng_init(void)
{
    lv_image_decoder_t * dec = lv_image_decoder_create();
    lv_image_decoder_set_info_cb(dec, decoder_info);
    lv_image_decoder_set_open_cb(dec, decoder_open);
    lv_image_decoder_set_close_cb(dec, decoder_close);

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    dec->name = DECODER_NAME;
#else
    lv_image_decoder_set_cache_free_cb(dec, NULL); /*Use general cache free method*/
#endif
}

void lv_port_libpng_release(void)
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
 * Get info about a PNG image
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

    if (src_type == LV_IMAGE_SRC_VARIABLE)
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        const lv_image_dsc_t * image_dsc = dsc->src;
#else
        const lv_image_dsc_t * image_dsc = src;
#endif
        uint8_t * raw_data = (uint8_t *)image_dsc->data;
        const uint32_t raw_data_size = image_dsc->data_size;
        uint32_t * size = ((uint32_t *)image_dsc->data) + 4;

        if (is_png(raw_data, raw_data_size) == true)
        {
            header->cf = LV_COLOR_FORMAT;
            /*The width and height are stored in Big endian format so convert them to little endian*/
            header->w = (int32_t)((size[0] & 0xff000000) >> 24) + ((size[0] & 0x00ff0000) >> 8);
            header->h = (int32_t)((size[1] & 0xff000000) >> 24) + ((size[1] & 0x00ff0000) >> 8);
            header->stride = (uint32_t)((float)header->w * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT));
            return LV_RESULT_OK;
        }
    }
    /*If it's a PNG file...*/
    else if (src_type == LV_IMAGE_SRC_FILE)
    {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        const char * fn = dsc->src;
#else
        const char * fn = src;
#endif

        /*Check the extension*/
        if (lv_strcmp(lv_fs_get_ext(fn), "png") == 0)
        {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
            lv_fs_file_t *fp = &dsc->file;
#else
            lv_fs_file_t f;
            lv_fs_file_t *fp = &f;

            lv_fs_res_t res = lv_fs_open(fp, fn, LV_FS_MODE_RD);
            if (res != LV_FS_RES_OK) 
                return LV_RESULT_INVALID;
#endif

            /* Read the width and height from the file. They have a constant location:
            * [16..19]: width
            * [20..23]: height
            */
            uint8_t buf[24];
            uint32_t rn;
            lv_fs_read(fp, buf, sizeof(buf), &rn);
            lv_fs_close(fp);

            if (rn != sizeof(buf))
                return LV_RESULT_INVALID;

            if (!is_png(buf, rn))
                return LV_RESULT_INVALID;

            uint32_t * size = (uint32_t *)&buf[16];
            /*Save the data in the header*/
            header->cf = LV_COLOR_FORMAT;

            /*The width and height are stored in Big endian format so convert them to little endian*/
            header->w = (int32_t)((size[0] & 0xff000000) >> 24) + ((size[0] & 0x00ff0000) >> 8);
            header->h = (int32_t)((size[1] & 0xff000000) >> 24) + ((size[1] & 0x00ff0000) >> 8);
            header->stride = (uint32_t)((float)header->w * lv_port_get_bytes_per_pixel(LV_COLOR_FORMAT));
            return LV_RESULT_OK;
        }
    }

    return LV_RESULT_INVALID;         /*If didn't succeeded earlier then it's an error*/
}

/**
 * Open a PNG image and return the decided image
 * @param decoder pointer to the decoder
 * @param dsc     pointer to the decoder descriptor
 * @return LV_RESULT_OK: no error; LV_RESULT_INVALID: can't open the image
 */
static lv_result_t decoder_open(lv_image_decoder_t * decoder, lv_image_decoder_dsc_t * dsc)
{
    LV_UNUSED(decoder); /*Unused*/

    lv_draw_buf_t * decoded = NULL;

    if (dsc->src_type == LV_IMAGE_SRC_VARIABLE)
    {
        const lv_image_dsc_t * image_dsc = dsc->src;
        if (image_dsc->data_size < PNG_HEADER_SIZE)
            return LV_RESULT_INVALID;

        decoded = decode_png_memory((const unsigned char *)image_dsc->data, image_dsc->data_size);
        if(decoded == NULL) {
            return LV_RESULT_INVALID;
        }
    }
    /*If it's a PNG file...*/
    else if(dsc->src_type == LV_IMAGE_SRC_FILE) {
        const char * fn = dsc->src;
        if (lv_strcmp(lv_fs_get_ext(fn), "png") != 0)
            return LV_RESULT_INVALID;

        decoded = decode_png_file(fn);
        if(decoded == NULL) {
            return LV_RESULT_INVALID;
        }
    }
    else
        return LV_RESULT_INVALID;

    lv_draw_buf_t * adjusted = lv_image_decoder_post_process(dsc, decoded);
    if(adjusted == NULL) {
#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
        lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
        LV_PROFILER_DECODER_END_TAG("lv_port_libpng_decoder_open");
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
        LV_PROFILER_DECODER_END_TAG("lv_port_libpng_decoder_open");
#endif
        return LV_RESULT_OK;
    }

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    /*If the image cache is disabled, just return the decoded image*/
    if(!lv_image_cache_is_enabled()) {
        LV_PROFILER_DECODER_END_TAG("lv_libpng_decoder_open");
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
            LV_LOG_ERROR("failed to caching\n");

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
            lv_draw_buf_destroy_user(image_cache_draw_buf_handlers, decoded);
            LV_PROFILER_DECODER_END_TAG("lv_libpng_decoder_open");
#endif
        }
    }
#endif

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    LV_PROFILER_DECODER_END_TAG("lv_libpng_decoder_open");
#endif

    return LV_RESULT_OK;     /*The image is fully decoded. Return with its pointer*/
}

/**
 * Free the allocated resources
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

static uint8_t * alloc_file(const char * filename, uint32_t * size)
{
    uint8_t * data = NULL;
    lv_fs_file_t f;
    uint32_t data_size;
    uint32_t rn;
    lv_fs_res_t res;

    *size = 0;

    res = lv_fs_open(&f, filename, LV_FS_MODE_RD);
    if(res != LV_FS_RES_OK) {
        LV_LOG_WARN("can't open %s", filename);
        return NULL;
    }

    res = lv_fs_seek(&f, 0, LV_FS_SEEK_END);
    if(res != LV_FS_RES_OK) {
        goto failed;
    }

    res = lv_fs_tell(&f, &data_size);
    if(res != LV_FS_RES_OK) {
        goto failed;
    }

    res = lv_fs_seek(&f, 0, LV_FS_SEEK_SET);
    if(res != LV_FS_RES_OK) {
        goto failed;
    }

    /*Read file to buffer*/
    data = lv_malloc(data_size);
    if(data == NULL) {
        LV_LOG_WARN("malloc failed for data");
        goto failed;
    }

    res = lv_fs_read(&f, data, data_size, &rn);

    if(res == LV_FS_RES_OK && rn == data_size) {
        *size = rn;
    }
    else {
        LV_LOG_WARN("read file failed");
        lv_free(data);
        data = NULL;
    }

failed:
    lv_fs_close(&f);

    return data;
}

static lv_draw_buf_t *decode_png_file(const char * filename)
{
    int ret;

    /*Prepare png_image*/
    png_image image;
    lv_memzero(&image, sizeof(image));
    image.version = PNG_IMAGE_VERSION;

    uint32_t data_size;
    uint8_t * data = alloc_file(filename, &data_size);
    if(data == NULL) {
        LV_LOG_WARN("can't load file: %s", filename);
        return NULL;
    }

    /*Ready to read file*/
    ret = png_image_begin_read_from_memory(&image, data, data_size);
    if(!ret) {
        LV_LOG_ERROR("png file: %s read failed: %d", filename, ret);
        lv_free(data);
        return NULL;
    }

    /*Set color format*/
    image.format = PNG_FORMAT_BGRA;

    /*Alloc image buffer*/
    lv_draw_buf_t * decoded;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    decoded = lv_draw_buf_create_ex(image_cache_draw_buf_handlers, image.width, image.height,
                                    LV_COLOR_FORMAT, 0);
#else
    decoded = lv_draw_buf_create(image.width, image.height, LV_COLOR_FORMAT, 0);
#endif

    if(decoded == NULL) {
        LV_LOG_ERROR("alloc PNG_IMAGE_SIZE(%" LV_PRIu32 ") failed: %s", (uint32_t)PNG_IMAGE_SIZE(image), filename);
        lv_free(data);
        return NULL;
    }

    /* PNG_FORMAT_BGRA matches LV_COLOR_FORMAT_ARGB8888 (lv_color32_t: B,G,R,A in memory). */
    ret = png_image_finish_read(&image, NULL, decoded->data,
                                (png_int_32)decoded->header.stride, NULL);
    png_image_free(&image);
    lv_free(data);
    if(!ret) {
        LV_LOG_ERROR("png decode failed: %d", ret);
        lv_draw_buf_destroy(decoded);
        return NULL;
    }

    return decoded;
}

static lv_draw_buf_t *decode_png_memory(const char *data, uint32_t data_size)
{
    int ret;

    /*Prepare png_image*/
    png_image image;
    lv_memzero(&image, sizeof(image));
    image.version = PNG_IMAGE_VERSION;

    /*Ready to read file*/
    ret = png_image_begin_read_from_memory(&image, data, data_size);
    if(!ret) {
        LV_LOG_ERROR("failed to deocder png[ret:%d]", ret);
        return NULL;
    }

    /*Set color format*/
    image.format = PNG_FORMAT_BGRA;

    /*Alloc image buffer*/
    lv_draw_buf_t * decoded;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    decoded = lv_draw_buf_create_ex(image_cache_draw_buf_handlers, image.width, image.height,
                                    LV_COLOR_FORMAT, 0);
#else
    decoded = lv_draw_buf_create(image.width, image.height, LV_COLOR_FORMAT, 0);
#endif

    if(decoded == NULL) {
        LV_LOG_ERROR("alloc PNG_IMAGE_SIZE(%" LV_PRIu32 ") failed", (uint32_t)PNG_IMAGE_SIZE(image));
        return NULL;
    }

    ret = png_image_finish_read(&image, NULL, decoded->data,
                                (png_int_32)decoded->header.stride, NULL);
    png_image_free(&image);

    if(!ret) {
        LV_LOG_ERROR("png decode failed: %d", ret);
        lv_draw_buf_destroy(decoded);
        return NULL;
    }

    return decoded;
}

static int is_png(const uint8_t * data, size_t len)
{
    const uint8_t magic[] = {0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a};
    return (memcmp(data, magic, sizeof(magic)) == 0);
}

#endif /*CONFIG_LV_PORT_LIBPNG*/
