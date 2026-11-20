// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/ui/common.
 *
 * GUI module error code definitions.
 * - Covers LVGL, AWTK, Graphics submodules.
 */

#ifndef FRAMEWORK_GUI_ERROR_H
#define FRAMEWORK_GUI_ERROR_H

#include "system_error.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * GUI Module Error Type
 * ============================================================================ */
typedef system_error_t gui_error_t;

/* ============================================================================
 * Base Error Codes (common to all GUI submodules)
 * ============================================================================ */
#define GUI_OK                              SYSTEM_SUCCESS
#define GUI_ERROR_INVALID_PARAM             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_INVALID_PARAM)
#define GUI_ERROR_NOT_INIT                  SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_NOT_INIT)
#define GUI_ERROR_MEMORY                    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_MEMORY)
#define GUI_ERROR_TIMEOUT                   SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_TIMEOUT)
#define GUI_ERROR_NOT_FOUND                 SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_NOT_FOUND)
#define GUI_ERROR_ALREADY_EXISTS            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_ALREADY_EXISTS)
#define GUI_ERROR_BUSY                      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_BUSY)
#define GUI_ERROR_IO                        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_IO)
#define GUI_ERROR_NOT_SUPPORTED             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_NOT_SUPPORTED)
#define GUI_ERROR_INVALID_STATE             SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_INVALID_STATE)
#define GUI_ERROR_OPERATION_FAILED          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_OPERATION_FAILED)
#define GUI_ERROR_DEVICE_NOT_AVAILABLE      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, ERROR_DEVICE_NOT_AVAILABLE)

/* ============================================================================
 * Display Specific Error Codes (0x0017 - 0x001F)
 * ============================================================================ */
#define GUI_ERROR_DISPLAY_NOT_FOUND         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0017)
#define GUI_ERROR_DISPLAY_INIT_FAILED       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0018)
#define GUI_ERROR_DISPLAY_REFRESH_FAILED    SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0019)
#define GUI_ERROR_DISPLAY_BUFFER_FULL       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x001A)

/* ============================================================================
 * Input Device Specific Error Codes (0x0020 - 0x002F)
 * ============================================================================ */
#define GUI_ERROR_INDEV_NOT_FOUND           SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0020)
#define GUI_ERROR_INDEV_INIT_FAILED         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0021)
#define GUI_ERROR_INDEV_READ_FAILED         SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0022)

/* ============================================================================
 * Widget/Object Specific Error Codes (0x0030 - 0x003F)
 * ============================================================================ */
#define GUI_ERROR_WIDGET_CREATE_FAILED      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0030)
#define GUI_ERROR_WIDGET_NOT_FOUND          SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0031)
#define GUI_ERROR_WIDGET_INVALID_TYPE       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0032)

/* ============================================================================
 * Resource Specific Error Codes (0x0040 - 0x004F)
 * ============================================================================ */
#define GUI_ERROR_RESOURCE_NOT_FOUND        SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0040)
#define GUI_ERROR_RESOURCE_LOAD_FAILED      SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0041)
#define GUI_ERROR_FONT_NOT_FOUND            SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0042)
#define GUI_ERROR_IMAGE_DECODE_FAILED       SYSTEM_ERROR_CODE(FRAMEWORK_DOMAIN, FRAMEWORK_MODULE_GUI, 0x0043)

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_GUI_ERROR_H */

