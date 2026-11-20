// SPDX-License-Identifier: Apache-2.0
/**
 * File:   image_loader_anyka_vdec.c
 * vdec硬件解码适配
 */

/**
 * History:
 * ================================================================
 * 2023-9-15 he taigang  created
 *
 */

#include "image_loader_anyka_vdec.h"

#if WITH_ANYKA_VDEC

#include "tkc/mem.h"
#include "tkc/time_now.h"

#define STB_IMAGE_IMPLEMENTATION
#include "base/image_loader.h"
#include "stb/stb_image.h"
#include "awtk_config.h"

#include "ak_common.h"
#include "ak_common_graphics.h"
#include "ak_vdec.h"
#include "ak_tde.h"
#include "ak_mem.h"
#define DEBUG 1


#ifndef JPG_MAX_WIDTH
#define JPG_MAX_WIDTH   1280
#endif // JPG_MAX_WIDTH

#ifndef JPEG_MAX_HEIGHT
#define JPEG_MAX_HEIGHT   720
#endif // JPG_MAX_WIDTH

int vdec_handle = -1;

int image_loader_vdec_open(void)
{
  int ret = -1;

    /* open vdec */
    struct ak_vdec_param param = {0};
    param.vdec_type = MJPEG_ENC_TYPE;
    param.sc_width = JPG_MAX_WIDTH;          //vdec width res set
    param.sc_height = JPEG_MAX_HEIGHT;       //vdec height res set
    param.output_type = AK_YUV420SP;
    param.frame_buf_num = 2 ;
    param.stream_buf_size = 300*1024 ;  //图片缓存空间大小，默认：300k

    /* open the vdec */
    ret = ak_vdec_open(&param, &vdec_handle);
    if(ret != 0)
    {
      log_error("%s failed!\n", __func__);
    }else{
      log_warn("%s success!\n", __func__);
    }

    return ret;
}

void image_loader_vdec_close(void)
{
    int Status = 0;

    while(Status == 0)
    {
      ak_vdec_get_decode_finish(vdec_handle, &Status);
      /* true means finished */
      if(Status)
      {
          log_warn("id is [%d] Status [%d]\n", vdec_handle, Status);
      }else{
        ak_sleep_ms(10);
      }
    }
    ak_vdec_close(vdec_handle);
    vdec_handle = -1;
}

static void decode_stream(int handle_id, unsigned char *data, int read_len)
{
    int send_len = 0;
    int dec_len = 0;
    int ret = 0;

    return_if_fail(handle_id != -1);
    /* cycle to send the data to decode */
    while (read_len > 0)
    {
        /* send stream to decode */
        //printf("[%d] vdec_%d send frame \n",get_tick_count(),handle_id);
        ret = ak_vdec_send_stream(handle_id, &data[send_len], read_len, 1, &dec_len);
        if (ret !=  0)
        {
            log_error("write video data failed!\n");
            break;
        }

        /* record the length to send to decoder */
        read_len -= dec_len;
        send_len += dec_len;
    }
}

/**************************************************************************
 * @brief 图像格式转化及拷贝函数
 * @param unsigned char *pSrc, 源图片地址
 * @param int iFmtSrc,         源图片格式
 * @param int iSrcWith,        源图片宽度
 * @param int iSrcHeigth,      源图片高度
 * @param int iPosWith,        选取源图片有效区域宽度
 * @param int iPosHeigth,      选取源图片有效区域高度
 * @param unsigned char *pDst, 目标图片存放地址
 * @param int iFmtDst,         目标图片格式
 * @param int iDstWith,        目标图片宽度
 * @param int iDstHeigth       目标图片高度
 * @return 成功-0 失败:>0的错误码
 *************************************************************************/
static int anyka_image_tde_copy(unsigned char *pSrc, int iFmtSrc, int iSrcWith, int iSrcHeigth, int iPosWith, int iPosHeigth, unsigned char *pDst, int iFmtDst, int iDstWith, int iDstHeigth)
{
    struct ak_tde_layer SrcLayer, DstLayer;
    int Ret = -1;

    memset(&SrcLayer, 0, sizeof(struct ak_tde_layer));
    memset(&DstLayer, 0, sizeof(struct ak_tde_layer));

    SrcLayer.width = iSrcWith;
    SrcLayer.height = iSrcHeigth;
    SrcLayer.pos_left = 0;
    SrcLayer.pos_top = 0;
    SrcLayer.pos_width = iPosWith;
    SrcLayer.pos_height = iPosHeigth;
    SrcLayer.format_param = iFmtSrc;
    ak_mem_dma_vaddr2paddr(pSrc , (unsigned long *)&SrcLayer.phyaddr);

    DstLayer.width = iDstWith;
    DstLayer.height = iDstHeigth;
    DstLayer.pos_left = 0;
    DstLayer.pos_top = 0;
    DstLayer.pos_width = iDstWith;
    DstLayer.pos_height = iDstHeigth;
    DstLayer.format_param = iFmtDst;
    ak_mem_dma_vaddr2paddr(pDst , (unsigned long *)&DstLayer.phyaddr);
    Ret = ak_tde_opt_blit(&SrcLayer, &DstLayer);
    return (Ret);
}
// jpg解码中require_bgra参数无效，因为jpg都是解码为不带alpha参数的rgb图片
ret_t anyka_load_image(int32_t subtype, const uint8_t* buff, uint32_t buff_size, bitmap_t* image,
                     bool_t require_bgra, bool_t enable_bgr565, bool_t enable_rgb565) {
  ret_t ret = RET_FAIL;
  int iFmtDst = GP_FORMAT_BGR565;
  uint64_t jpg_decode_time = 0;

  if (subtype == ASSET_TYPE_IMAGE_JPG && vdec_handle != -1) {  // 目前anyka平台芯片只支持jpg硬解码
#if (DEBUG)
    jpg_decode_time = time_now_ms();
#endif
    struct ak_vdec_frame frame;
    decode_stream(vdec_handle, buff, buff_size);

    /* inform that sending data is over */
    ak_vdec_end_stream(vdec_handle);
    ret = ak_vdec_get_frame(vdec_handle, &frame);
    return_value_if_fail(ret == 0, RET_FAIL);
    if(ret == 0)
    {
       // bitmap缓存申请
      memset(image, 0x00, sizeof(bitmap_t));
      if(enable_bgr565){
        iFmtDst = GP_FORMAT_RGB565;
        image->format = BITMAP_FMT_BGR565;
      }else if(enable_rgb565){
        iFmtDst = GP_FORMAT_BGR565;
        image->format = BITMAP_FMT_RGB565;
      }

      image->w = frame.width;
      image->h = frame.height;
      bitmap_set_line_length(image, 0);
      image->flags = BITMAP_FLAG_IMMUTABLE;
      if(bitmap_alloc_data(image) != RET_OK) goto end;

      uint8_t* bdata = bitmap_lock_buffer_for_write(image);
      if(bdata == NULL) goto end;

      ret = anyka_image_tde_copy(frame.frame_obj.data.data, 
                              GP_FORMAT_YUV420SP, 
                              frame.frame_obj.data.pitch_width, 
                              frame.frame_obj.data.pitch_height, 
                              frame.width,
                              frame.height,
                              bdata,
                              iFmtDst,
                              frame.width,
                              frame.height);
      if(ret)log_error("anyka_image_tde_copy err\n")
      bitmap_unlock_buffer(image);
end:
          /* relase the frame and push back to decoder */
      ak_vdec_release_frame(vdec_handle, &frame);
#if (DEBUG)
    log_debug("jpg time:%llu\r\n",time_now_ms()-jpg_decode_time);
#endif
    }
  }
  return ret;
}

static ret_t image_loader_37x_jpg_load(image_loader_t *l,
                                       const asset_info_t *asset,
                                       bitmap_t *image)
{
    ret_t ret = RET_OK;
    bool_t require_bgra = FALSE;
    bool_t enable_bgr565 = FALSE;
    bool_t enable_rgb565 = FALSE;
    return_value_if_fail(l != NULL && image != NULL, RET_BAD_PARAMS);
#if 0  // 目前anyka平台只支持jpg硬件解码，其他格式图片还不支持硬解码
    if (asset->subtype != ASSET_TYPE_IMAGE_JPG && asset->subtype != ASSET_TYPE_IMAGE_PNG &&
        asset->subtype != ASSET_TYPE_IMAGE_GIF && asset->subtype != ASSET_TYPE_IMAGE_BMP) {
      return RET_NOT_IMPL;
    }
#else
    if(asset->subtype != ASSET_TYPE_IMAGE_JPG) {
      return RET_NOT_IMPL;
    }

#endif

  #ifdef WITH_BITMAP_BGR565
    enable_bgr565 = TRUE;
  #endif /*WITH_BITMAP_BGR565*/

  #ifdef WITH_BITMAP_RGB565
    enable_rgb565 = TRUE;
  #endif /*WITH_BITMAP_RGB565*/

  #ifdef WITH_BITMAP_BGRA
    require_bgra = TRUE;
  #endif /*WITH_BITMAP_BGRA*/

    ret = anyka_load_image(asset->subtype, asset->data, asset->size, image, require_bgra, enable_bgr565,
                        enable_rgb565);

  #ifdef WITH_BITMAP_PREMULTI_ALPHA
    if (ret == RET_OK) {
      ret = bitmap_premulti_alpha(image);
    }
  #endif /*WITH_BITMAP_RGB565*/
    return ret;
}

static const image_loader_t anyka_37x_image_loader = {.load = image_loader_37x_jpg_load};

image_loader_t* image_loader_anyka_jpg() {
  return (image_loader_t*)&anyka_37x_image_loader;
}

#endif
