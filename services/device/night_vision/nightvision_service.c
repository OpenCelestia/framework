// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/night_vision.
 *
 * Night vision service layer implementation.
 * - Provides IRCUT, IR LED, photosensitive detection and video mode control.
 * - Uses hardware HAL interfaces (led.h, gpio.h, adc.h, ir.h) for hardware access.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>

#include "log.h"
#include "system_config.h"
#include "isp.h"
#include "ir.h"
#include "led.h"
#include "gpio.h"
#include "adc.h"
#include "nightvision_service.h"
#include "device.h"
#include "hardware.h"

#define LOG_TAG "NIGHTVISION_SERVICE"
#define STRING_LEN 128

/* White LED device name */
#define WHITE_LED_NAME              "witheled"

/* ADC channel names for photosensitive detection */
#define PS_ADC_CHANNEL_0            "in_voltage0"
#define PS_ADC_CHANNEL_1            "in_voltage1"
#define PS_ADC_CHANNEL_2            "in_voltage2"

/* Day/Night state definitions (VIDEO_DEV0, MODE_DAY, MODE_NIGHT defined in isp.h) */
#define STATE_DAY                   0
#define STATE_NIGHT                 1

/**
 * @brief Hardware photosensitive detection mode.
 */
typedef enum {
    HARDWARE_PS_AIN,                    /**< ADC analog input mode */
    HARDWARE_PS_GPIO                    /**< GPIO digital input mode */
} hw_ps_mode_t;

/**
 * @brief Hardware photosensitive control context.
 */
typedef struct {
    int is_initialized;                 /**< Initialization flag */
    hw_ps_mode_t mode;                  /**< Detection mode: 0=AIN, 1=GPIO */
    char adc_channel[32];               /**< ADC channel name for adc.h interface */
    char gpio_id[8];                    /**< GPIO port identifier */
    int pre_status;                     /**< Previous status: 0=day, 1=night */
    int day_level;                      /**< Day level: 0=low, 1=high */
    int high_level;                     /**< High threshold level */
    int low_level;                      /**< Low threshold level */
} hw_ps_context_t;

/* Static variables */
static const struct ir_module* s_ir_module = NULL;
static struct ir_device* s_ir_device = NULL;
static hw_ps_context_t s_hw_ps_ctx = {0};

/* Hardware device handles */
static const struct led_module* s_led_module = NULL;
static struct led_device* s_led_device = NULL;
static const struct gpio_module* s_gpio_module = NULL;
static struct gpio_device* s_gpio_device = NULL;
static const struct adc_module* s_adc_module = NULL;
static struct adc_device* s_adc_device = NULL;

static char *photosensitive_port = "";
static char *photosensitive_day_level = "";
static int photosensitive_higher_level = 0;
static int photosensitive_lower_level = 0;

/* Forward declarations */
static int read_photosensitive_conf(char *pc_conf);
static int nightvision_white_led_switch(int bOpen);

/* Initialize LED hardware module */
static int led_module_init(void)
{
    int ret;
    
    if (s_led_device != NULL) {
        return 0;  /* Already initialized */
    }
    
    ret = hw_get_module(LED_HARDWARE_MODULE_ID, (const struct hw_module_t **)&s_led_module);
    if (ret != 0) {
        log_error("Failed to get LED module: %d", ret);
        return -1;
    }
    
    ret = s_led_module->common.methods->open(&s_led_module->common, NULL, (struct hw_device_t **)&s_led_device);
    if (ret != 0) {
        log_error("Failed to open LED device: %d", ret);
        s_led_module = NULL;
        return -1;
    }
    
    log_info("LED module initialized successfully");
    return 0;
}

/* Initialize GPIO hardware module */
static int gpio_module_init(void)
{
    int ret;
    
    if (s_gpio_device != NULL) {
        return 0;  /* Already initialized */
    }
    
    ret = hw_get_module(GPIO_HARDWARE_MODULE_ID, (const struct hw_module_t **)&s_gpio_module);
    if (ret != 0) {
        log_error("Failed to get GPIO module: %d", ret);
        return -1;
    }
    
    ret = s_gpio_module->common.methods->open(&s_gpio_module->common, NULL, (struct hw_device_t **)&s_gpio_device);
    if (ret != 0) {
        log_error("Failed to open GPIO device: %d", ret);
        s_gpio_module = NULL;
        return -1;
    }
    
    log_info("GPIO module initialized successfully");
    return 0;
}

/* Initialize ADC hardware module */
static int adc_module_init(void)
{
    int ret;
    
    if (s_adc_device != NULL) {
        return 0;  /* Already initialized */
    }
    
    ret = hw_get_module(ADC_HARDWARE_MODULE_ID, (const struct hw_module_t **)&s_adc_module);
    if (ret != 0) {
        log_error("Failed to get ADC module: %d", ret);
        return -1;
    }
    
    ret = s_adc_module->common.methods->open(&s_adc_module->common, NULL, (struct hw_device_t **)&s_adc_device);
    if (ret != 0) {
        log_error("Failed to open ADC device: %d", ret);
        s_adc_module = NULL;
        return -1;
    }
    
    log_info("ADC module initialized successfully");
    return 0;
}

/* Initialize IR hardware module */
static int ir_module_init(void)
{
    int ret;
    
    if (s_ir_device != NULL) {
        log_warn("IR module already initialized");
        return 0;
    }
    
    /* Get IR module handle */
    ret = hw_get_module(IR_HARDWARE_MODULE_ID, (const struct hw_module_t **)&s_ir_module);
    if (ret != 0) {
        log_error("Failed to get IR module: %d", ret);
        return -1;
    }
    
    /* Open IR device */
    ret = s_ir_module->common.methods->open(&s_ir_module->common, NULL, (struct hw_device_t **)&s_ir_device);
    if (ret != 0) {
        log_error("Failed to open IR device: %d", ret);
        s_ir_module = NULL;
        return -1;
    }
    
    log_info("IR module initialized successfully");
    return 0;
}

/*
 * read_photosensitive_conf - read photosensitive config
 */
static int read_photosensitive_conf(char *pc_conf)
{
    int i_size;
    char *pc_buff = NULL;

    if (NULL == (pc_buff = read_file(pc_conf, &i_size))) {
        return false;
    }

    get_conf_str(pc_buff, "photosensitive_port", &photosensitive_port);
    get_conf_str(pc_buff, "photosensitive_day_level", &photosensitive_day_level);
    get_conf_int(pc_buff, "photosensitive_higher_level", &photosensitive_higher_level);
    get_conf_int(pc_buff, "photosensitive_lower_level", &photosensitive_lower_level);

    free(pc_buff);
    return true;
}

/* ========== IRCUT Service Implementation ========== */

int nightvision_service_ircut_init(const char *cfg_path)
{
    int ret;
    
    if (NULL == cfg_path) {
        log_error("cfg_path NULL.");
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    /* Initialize IR module if not already initialized */
    ret = ir_module_init();
    if (ret != 0) {
        log_error("Failed to initialize IR module");
        return DEVICE_ERROR_OPERATION_FAILED;
    }
    
    /* Call IR device ircut_init method */
    if (s_ir_device && s_ir_device->ircut_init) {
        ret = s_ir_device->ircut_init(s_ir_device, cfg_path);
        if (ret != 0) {
            log_error("Failed to initialize IRCUT");
            return DEVICE_ERROR_OPERATION_FAILED;
        }
        log_info("IRCUT initialized successfully");
        return 0;
    }
    
    log_error("IR device or ircut_init method is NULL");
    return DEVICE_ERROR_OPERATION_FAILED;
}

int nightvision_service_ircut_set(int status)
{
    if (s_ir_device == NULL) {
        log_error("IRCUT not initialized");
        return DEVICE_ERROR_NOT_INIT;
    }
    
    if ((0 != status) && (1 != status)) {
        log_error("invalid arg");
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    if (s_ir_device->ircut_set) {
        return s_ir_device->ircut_set(s_ir_device, status);
    }
    
    log_error("ircut_set method is NULL");
    return DEVICE_ERROR_NOT_INIT;
}

void nightvision_service_ircut_set_time(int time_ms)
{
    if (s_ir_device == NULL) {
        log_error("IRCUT not initialized");
        return;
    }
    
    if (s_ir_device->ircut_set_time) {
        s_ir_device->ircut_set_time(s_ir_device, time_ms);
    }
}

int nightvision_service_ircut_get_time(int *time_ms)
{
    if (NULL == time_ms) {
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    if (s_ir_device == NULL) {
        log_error("IRCUT not initialized");
        return DEVICE_ERROR_NOT_INIT;
    }
    
    if (s_ir_device->ircut_get_time) {
        return s_ir_device->ircut_get_time(s_ir_device, time_ms);
    }
    
    log_error("ircut_get_time method is NULL");
    return DEVICE_ERROR_NOT_INIT;
}

/* ========== IR LED Service Implementation ========== */

int nightvision_service_irled_init(int working_level)
{
    int ret;
    irled_param_t param = {0};
    
    /* Initialize IR module if not already initialized */
    ret = ir_module_init();
    if (ret != 0) {
        log_error("Failed to initialize IR module");
        return DEVICE_ERROR_OPERATION_FAILED;
    }
    
    param.working_level = working_level ? 1 : 0;
    
    if (s_ir_device && s_ir_device->irled_init) {
        ret = s_ir_device->irled_init(s_ir_device, &param);
        if (ret != 0) {
            log_error("Failed to initialize IRLED");
            return DEVICE_ERROR_OPERATION_FAILED;
        }
        log_info("IRLED initialized successfully, working_level:%d", param.working_level);
        return 0;
    }
    
    log_error("IR device or irled_init method is NULL");
    return DEVICE_ERROR_OPERATION_FAILED;
}

int nightvision_service_irled_get_status(int *status)
{
    if (!status) {
        log_error("status is NULL");
        return -1;
    }
    
    if (s_ir_device == NULL) {
        log_error("IRLED not initialized");
        return -1;
    }
    
    if (s_ir_device->irled_get_status) {
        return s_ir_device->irled_get_status(s_ir_device, status);
    }
    
    log_error("irled_get_status method is NULL");
    return -1;
}

int nightvision_service_irled_set_status(int status)
{
    if (s_ir_device == NULL) {
        log_error("IRLED not initialized");
        return -1;
    }

    if ((0 != status) && (1 != status)) {
        log_error("invalid arg");
        return DEVICE_ERROR_INVALID_PARAM;
    }
    
    if (s_ir_device->irled_set_status) {
        return s_ir_device->irled_set_status(s_ir_device, status);
    }
    
    log_error("irled_set_status method is NULL");
    return -1;
}

/* ========== Photosensitive Service Implementation ========== */

int nightvision_service_photosensitive_init(const char *cfg_path,
                                             nightvision_photosensitive_mode_t mode)
{
    if (NULL == cfg_path) {
        log_error("cfg_path NULL.\n");
        return DEVICE_ERROR_INVALID_PARAM;
    }

    if (mode != NV_PHOTOSENSITIVE_MODE_HD) {
        log_info("photosensitive mode is not hardware, skip init");
        return 0;
    }

    if (read_photosensitive_conf((char *)cfg_path)) {
        log_error("read conf %s failed.\n", cfg_path);
        return DEVICE_ERROR_IO;
    }

    if (0 == strncmp("saradc", photosensitive_port, 6)) {
        // ADC analog input mode - using hardware/include/adc.h interface
        int ret;
        
        s_hw_ps_ctx.mode = HARDWARE_PS_AIN;

        /* Initialize ADC module */
        ret = adc_module_init();
        if (ret != 0) {
            log_error("Failed to initialize ADC module");
            return DEVICE_ERROR_OPERATION_FAILED;
        }

        int ain_id = atoi(&photosensitive_port[6]);
        switch (ain_id) {
        case 0:
            strcpy(s_hw_ps_ctx.adc_channel, PS_ADC_CHANNEL_0);
            break;
        case 1:
            strcpy(s_hw_ps_ctx.adc_channel, PS_ADC_CHANNEL_1);
            break;
        case 2:
            strcpy(s_hw_ps_ctx.adc_channel, PS_ADC_CHANNEL_2);
            break;
        default:
            log_error("ain id err.\n");
            return DEVICE_ERROR_OPERATION_FAILED;
        }

        // day-level
        if (0 == strncmp("low", photosensitive_day_level, 3))
            s_hw_ps_ctx.day_level = 0;
        else
            s_hw_ps_ctx.day_level = 1;

        s_hw_ps_ctx.high_level = photosensitive_higher_level;
        s_hw_ps_ctx.low_level = photosensitive_lower_level;
    } else {
        // GPIO digital input mode - using hardware/include/gpio.h interface
        int ret;
        
        s_hw_ps_ctx.mode = HARDWARE_PS_GPIO;
        strcpy(s_hw_ps_ctx.gpio_id, photosensitive_port);

        /* Initialize GPIO module */
        ret = gpio_module_init();
        if (ret != 0) {
            log_error("Failed to initialize GPIO module");
            return DEVICE_ERROR_OPERATION_FAILED;
        }
        
        if (s_gpio_device == NULL) {
            log_error("GPIO device not available");
            return DEVICE_ERROR_OPERATION_FAILED;
        }

        /* Set GPIO direction to input (dir=0 means input) */
        if (s_gpio_device->set_direction) {
            ret = s_gpio_device->set_direction(s_gpio_device, photosensitive_port, 0);
            if (ret != 0) {
                log_error("gpio %s set direction failed: %d", photosensitive_port, ret);
                return DEVICE_ERROR_OPERATION_FAILED;
            }
        }

        /* Set GPIO drive strength (3) */
        if (s_gpio_device->set_drive_strength) {
            ret = s_gpio_device->set_drive_strength(s_gpio_device, photosensitive_port, 3);
            if (ret != 0) {
                log_error("gpio %s set drive strength failed: %d", photosensitive_port, ret);
                return DEVICE_ERROR_OPERATION_FAILED;
            }
        }

        /* Set GPIO pull polarity (1=pull-up) */
        if (s_gpio_device->set_pull_polarity) {
            ret = s_gpio_device->set_pull_polarity(s_gpio_device, photosensitive_port, 1);
            if (ret != 0) {
                log_error("gpio %s set pull polarity failed: %d", photosensitive_port, ret);
                return DEVICE_ERROR_OPERATION_FAILED;
            }
        }

        /* Enable GPIO pull resistor */
        if (s_gpio_device->enable_pull) {
            ret = s_gpio_device->enable_pull(s_gpio_device, photosensitive_port, 1);
            if (ret != 0) {
                log_error("gpio %s enable pull failed: %d", photosensitive_port, ret);
                return DEVICE_ERROR_OPERATION_FAILED;
            }
        }

        /* Set GPIO slew rate (1=fast) */
        if (s_gpio_device->set_slew_rate) {
            ret = s_gpio_device->set_slew_rate(s_gpio_device, photosensitive_port, 1);
            if (ret != 0) {
                log_error("gpio %s set slew rate failed: %d", photosensitive_port, ret);
                return DEVICE_ERROR_OPERATION_FAILED;
            }
        }

        // day-level
        if (0 == strncmp("low", photosensitive_day_level, 3))
            s_hw_ps_ctx.day_level = 0;
        else
            s_hw_ps_ctx.day_level = 1;
    }

    s_hw_ps_ctx.is_initialized = 1;
    return true;
}

int nightvision_service_photosensitive_get(int *day_night)
{
    uint8_t adc_buffer[8] = {0};
    uint32_t gpio_level = 0;
    int value = 0;
    int ret;

    if (NULL == day_night) {
        log_error("param is null.\n");
        return DEVICE_ERROR_INVALID_PARAM;
    }

    if (!s_hw_ps_ctx.is_initialized) {
        log_error("hw ps is not inited.\n");
        return DEVICE_ERROR_NOT_INIT;
    }

    if (HARDWARE_PS_AIN == s_hw_ps_ctx.mode) {
        /* Read ADC value using hardware/include/adc.h interface */
        if (s_adc_device == NULL || s_adc_device->read == NULL) {
            log_error("ADC device not available");
            return DEVICE_ERROR_OPERATION_FAILED;
        }
        
        ret = s_adc_device->read(s_adc_device, s_hw_ps_ctx.adc_channel, adc_buffer, sizeof(adc_buffer));
        if (ret != 0) {
            log_info("ADC channel %s can't read: %d", s_hw_ps_ctx.adc_channel, ret);
            return DEVICE_ERROR_OPERATION_FAILED;
        }

        value = atoi((char *)adc_buffer);
        log_warn("hd read ain level: %d\n", value);

        if (s_hw_ps_ctx.day_level) {
            // day level is high
            if (value >= s_hw_ps_ctx.high_level) {
                *day_night = STATE_DAY;
                s_hw_ps_ctx.pre_status = STATE_DAY;
            } else if (value <= s_hw_ps_ctx.low_level) {
                *day_night = STATE_NIGHT;
                s_hw_ps_ctx.pre_status = STATE_NIGHT;
            } else {
                *day_night = s_hw_ps_ctx.pre_status;
            }
        } else {
            // day level is low
            if (value >= s_hw_ps_ctx.high_level) {
                *day_night = STATE_NIGHT;
                s_hw_ps_ctx.pre_status = STATE_NIGHT;
            } else if (value <= s_hw_ps_ctx.low_level) {
                *day_night = STATE_DAY;
                s_hw_ps_ctx.pre_status = STATE_DAY;
            } else {
                *day_night = s_hw_ps_ctx.pre_status;
            }
        }
    } else {
        /* Read GPIO value using hardware/include/gpio.h interface */
        if (s_gpio_device == NULL || s_gpio_device->get_input_level == NULL) {
            log_error("GPIO device not available");
            return DEVICE_ERROR_OPERATION_FAILED;
        }
        
        ret = s_gpio_device->get_input_level(s_gpio_device, s_hw_ps_ctx.gpio_id, &gpio_level);
        if (ret != 0) {
            log_error("GPIO %s can't read: %d", s_hw_ps_ctx.gpio_id, ret);
            return DEVICE_ERROR_OPERATION_FAILED;
        }

        value = (int)gpio_level;
        log_warn("hd read gpio value: %d\n", value);
        if (value == s_hw_ps_ctx.day_level)
            *day_night = STATE_DAY;
        else
            *day_night = STATE_NIGHT;
    }

    return true;
}

/* ========== Video Mode Service Implementation ========== */

static int nightvision_white_led_switch(int bOpen)
{
    int ret;
    
    log_info("white_led switch bOpen = %d", bOpen);

    /* Initialize LED module if not already initialized */
    ret = led_module_init();
    if (ret != 0) {
        log_error("Failed to initialize LED module");
        return -1;
    }
    
    if (s_led_device == NULL || s_led_device->set_state == NULL) {
        log_error("LED device not available");
        return -1;
    }
    
    /* Control white LED using hardware/include/led.h interface */
    ret = s_led_device->set_state(s_led_device, WHITE_LED_NAME, bOpen ? 1 : 0);
    if (ret != 0) {
        log_error("Failed to set white LED state: %d", ret);
        return -1;
    }
    
    return 0;
}

int nightvision_service_set_video_mode(nightvision_state_t state, int dev_id)
{
    int ret = 0;

    if (NV_STATE_DAY == state) {
        log_info("switching to day mode");
        nightvision_service_ircut_set(0);  /* IRCUT off before ISP day mode */
        ret = isp_switch_mode(dev_id, MODE_DAY);
        nightvision_service_irled_set_status(0);
        nightvision_white_led_switch(0);
    } else if (NV_STATE_NIGHT_IR == state) {
        log_info("switching to IR night mode");
        nightvision_service_irled_set_status(1);
        ret = isp_switch_mode(dev_id, MODE_NIGHT);
        nightvision_service_ircut_set(1);  /* IRCUT on after ISP night mode */
        nightvision_white_led_switch(0);
    } else if (NV_STATE_NIGHT_WHITE_LED == state) {
        log_info("switching to white LED night mode");
        nightvision_service_irled_set_status(0);
        ret = isp_switch_mode(dev_id, MODE_DAY);
        nightvision_service_ircut_set(0);
        nightvision_white_led_switch(1);
    }

    if (ret != 0) {
        log_error("video mode switch failed: state=%d, ret=%d", state, ret);
    }
    return ret;
}

