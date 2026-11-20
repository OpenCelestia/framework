// SPDX-License-Identifier: Apache-2.0
/**
 * @brief anyka 37x hard jpg decoder interface file.
 * Copyright (C) 2023 Anyka (GuangZhou) Microelectronics Technology Co., Ltd.
 */

#ifndef FRAMEWORK_IMAGE_LOADER_ANYKA_VDEC_H
#define FRAMEWORK_IMAGE_LOADER_ANYKA_VDEC_H

#include "base/image_loader.h"
#include "tkc/types_def.h"

BEGIN_C_DECLS

#if WITH_ANYKA_VDEC

int image_loader_vdec_open(void);

/**
 * @class image_loader_anyka_jpg
 * @parent image_loader_t
 * anyka图片加载器。
 *
 * image_loader_anyka_jpg主要用于加载jpg格式的图片，只支持baseline、yuv420的jpg图片。
 *
 * @annotation["fake"]
 *
 * @return {image_loader_t*} 返回图片加载器对象。
 */
image_loader_t* image_loader_anyka_jpg(void);


/**
 * @method stb_load_image
 * 加载图片。
 *
 * @annotation ["static"]
 * @param {int32_t} subtype 资源类型。
 * @param {const uint8_t*} buff 资源数据。
 * @param {uint32_t} buff_size 资源数据长度。
 * @param {bitmap_t*} image image 对象。
 * @param {bool_t} require_bgra require_bgra
 * @param {bool_t} enable_bgr565 enable_bgr565
 * @param {bool_t} enable_rgb565 enable_rgb565
 *
 * @return {ret_t} 返回RET_OK表示成功，否则表示失败。
 */
ret_t anyka_load_image(int32_t subtype, const uint8_t* buff, uint32_t buff_size, bitmap_t* image,
                     bool_t require_bgra, bool_t enable_bgr565, bool_t enable_rgb565);
#endif

END_C_DECLS

#endif /*TK_IMAGE_LOADER_STB_H*/
