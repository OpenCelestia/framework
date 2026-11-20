// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/led.
 *
 * LED manager implementation.
 * - Provides unified LED control interface with multi-LED support.
 * - Supports blink modes, breathing effects and priority-based scene management.
 * - References Android NotificationManager and Linux LED class design.
 */

#include "device.h"    /* framework/services/device/include/device.h */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include <errno.h>
#include <stddef.h>

#include "led.h"       /* hardware/include/led.h */
#include "hardware.h"  /* hardware/include/hardware.h */
#include "log.h"       /* system/core log module */
#include "system_thread.h"

#define LOG_TAG "LED_MGR"

/* ============================================================================
 * LED Device Name Mapping
 * ============================================================================ */

/**
 * @brief Convert LED type to hardware device name.
 * @param type  LED type identifier.
 * @return Device name string, or NULL if type is invalid.
 */
static const char* led_type_to_name(led_type_t type)
{
    switch (type) {
        case LED_TYPE_STATUS_RED:  return "red_led";
        case LED_TYPE_STATUS_BLUE:  return "blue_led";
        case LED_TYPE_IR:          return "irled";
        case LED_TYPE_PILOT:        return "state_led";
        default:                    return NULL;
    }
}

/* ============================================================================
 * Scene Management Structures
 * ============================================================================ */

/**
 * @brief Scene entry structure.
 */
typedef struct {
    led_scene_config_t config;    /**< Scene configuration */
    bool registered;               /**< Whether scene is registered */
} scene_entry_t;

/* ============================================================================
 * Blink Thread Data Structures
 * ============================================================================ */

/**
 * @brief Blink thread data structure.
 */
typedef struct {
    led_type_t type;              /**< LED type */
    led_mode_t mode;              /**< LED mode */
    uint32_t brightness;          /**< Target brightness value */
    led_blink_params_t blink;     /**< Blink parameters */
    int thread_handle;             /**< Thread handle */
    int running;                   /**< Thread running flag */
    uint32_t current_brightness;  /**< Current brightness value (for breathing mode) */
    int direction;                /**< Fade direction: 1=fade in, -1=fade out */
} blink_thread_data_t;

/* ============================================================================
 * Global Variables
 * ============================================================================ */

static struct hw_device_t *g_led_device = NULL;
static const struct hw_module_t *g_led_module = NULL;
static int g_initialized = 0;

static scene_entry_t g_scenes[LED_SCENE_MAX];
static blink_thread_data_t g_blink_threads[LED_TYPE_MAX];

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;

/* ============================================================================
 * Blink Thread Implementation
 * ============================================================================ */

/**
 * @brief Blink thread function.
 * @details Handles LED blink and breathing effects in a separate thread.
 * @param arg  Pointer to blink_thread_data_t structure.
 * @return 0 on success, negative error code on failure.
 */
static int blink_thread_func(void *arg)
{
    blink_thread_data_t *data = (blink_thread_data_t *)arg;
    struct led_device *led_dev = (struct led_device *)g_led_device;
    const char *name = led_type_to_name(data->type);
    int on = 1;

    if (!name || !led_dev) {
        log_error("Invalid LED name or device in blink thread");
        return DEVICE_ERROR_INVALID_PARAM;
    }

    while (data->running) {
        if (data->mode == LED_MODE_BLINK) {
            // Blink mode: toggle on/off
            led_dev->set_state(led_dev, name, on ? data->brightness : 0);
            usleep(on ? (data->blink.on_ms * 1000) : (data->blink.off_ms * 1000));
            on = !on;
        } else if (data->mode == LED_MODE_BREATHE) {
            // Breathing mode: gradual brightness transition
            // Using linear fade (can also use sine wave for smoother effect)
            uint32_t max_brightness = data->brightness ? data->brightness : LED_BRIGHTNESS_MAX;
            uint32_t min_brightness = max_brightness / 10;  // Min brightness is 10% of max
            
            // Calculate step value (update every 10ms, one cycle ~2 seconds)
            uint32_t steps_per_cycle = 200;  // 200 steps per cycle (2s / 10ms)
            uint32_t brightness_range = max_brightness - min_brightness;
            uint32_t brightness_step = brightness_range / steps_per_cycle;
            
            if (brightness_step == 0) {
                brightness_step = 1;
            }
            
            // Initialize brightness if not set
            if (data->current_brightness == 0) {
                data->current_brightness = min_brightness;
                data->direction = 1;
            }
            
            // Update brightness
            if (data->direction > 0) {
                // Fade in
                data->current_brightness += brightness_step;
                if (data->current_brightness >= max_brightness) {
                    data->current_brightness = max_brightness;
                    data->direction = -1;
                }
            } else {
                // Fade out
                if (data->current_brightness > brightness_step) {
                    data->current_brightness -= brightness_step;
                } else {
                    data->current_brightness = min_brightness;
                    data->direction = 1;
                }
            }
            
            // Set brightness
            led_dev->set_brightness(led_dev, name, data->current_brightness);
            
            // Update interval (10ms)
            usleep(10000);
        } else {
            // Mode changed, exit thread
            break;
        }
    }

    return 0;
}

/**
 * @brief Start blink thread for LED.
 * @param data  Pointer to blink thread data structure.
 * @return 0 on success, negative error code on failure.
 */
static int start_blink_thread(blink_thread_data_t *data)
{
    if (data->thread_handle != 0) {
        /* Stop old thread */
        data->running = 0;
        thread_destroy(data->thread_handle);
        data->thread_handle = 0;
    }

    if (data->mode == LED_MODE_BLINK || data->mode == LED_MODE_BREATHE) {
        data->running = 1;
        /* Create thread using system thread interface */
        const char *thread_name = (data->mode == LED_MODE_BLINK) ? "led_blink" : "led_breathe";
        int ret = thread_create(&data->thread_handle, blink_thread_func, data, 
                            thread_name, 0, -1);
        if (ret != 0 || data->thread_handle == 0) {
            log_error("LED thread create failed: mode=%d, ret=%d", data->mode, ret);
            data->running = 0;
            return DEVICE_ERROR_OPERATION_FAILED;
        }
    }

    return 0;
}

/**
 * @brief Stop all running blink threads.
 */
static void stop_all_blink_threads(void)
{
    int i;
    for (i = 0; i < LED_TYPE_MAX; i++) {
        if (g_blink_threads[i].running) {
            g_blink_threads[i].running = 0;
            if (g_blink_threads[i].thread_handle != 0) {
                thread_destroy(g_blink_threads[i].thread_handle);
                g_blink_threads[i].thread_handle = 0;
            }
        }
    }
}

/* ============================================================================
 * LED Hardware Control
 * ============================================================================ */

/**
 * @brief Set LED hardware state.
 * @param type        LED type identifier.
 * @param mode        LED operation mode.
 * @param brightness  Brightness level (0-255).
 * @return 0 on success, negative error code on failure.
 */
static int led_set_hardware(led_type_t type, led_mode_t mode, uint32_t brightness)
{
    struct led_device *led_dev = (struct led_device *)g_led_device;
    const char *name = led_type_to_name(type);

    if (!name || !led_dev) {
        return DEVICE_ERROR_LED_NOT_FOUND;
    }

    switch (mode) {
        case LED_MODE_OFF:
            return led_dev->set_state(led_dev, name, 0);
        
        case LED_MODE_ON:
            return led_dev->set_state(led_dev, name, brightness ? 1 : 0);
        
        case LED_MODE_BLINK:
            /* Blink mode is controlled by thread */
            return DEVICE_OK;
        
        case LED_MODE_BREATHE:
            /* Breathing mode is controlled by thread */
            return DEVICE_OK;
        
        default:
            return DEVICE_ERROR_LED_INVALID_MODE;
    }
}

/* ============================================================================
 * Scene Management
 * ============================================================================ */

/**
 * @brief Find scene entry by scene identifier.
 * @param scene  Scene identifier.
 * @return Pointer to scene entry, or NULL if invalid.
 */
static scene_entry_t* find_scene(led_scene_t scene)
{
    if (scene < LED_SCENE_MAX) {
        return &g_scenes[scene];
    }
    return NULL;
}

/**
 * @brief Find scene with highest priority among active scenes.
 * @return Pointer to highest priority scene entry, or NULL if no active scene.
 */
static scene_entry_t* find_highest_priority_scene(void)
{
    scene_entry_t *highest = NULL;
    int i;

    for (i = LED_PRIORITY_CRITICAL; i >= LED_PRIORITY_LOW; i--) {
        int j;
        for (j = 0; j < LED_SCENE_MAX; j++) {
            if (g_scenes[j].registered && 
                g_scenes[j].config.active && 
                g_scenes[j].config.priority == i) {
                highest = &g_scenes[j];
                return highest;
            }
        }
    }

    return highest;
}

/**
 * @brief Apply scene configuration to hardware.
 * @param config  Pointer to scene configuration structure.
 */
static void apply_scene_config(const led_scene_config_t *config)
{
    // Apply red LED configuration
    if (config->red_led.mode == LED_MODE_BLINK || config->red_led.mode == LED_MODE_BREATHE) {
        g_blink_threads[LED_TYPE_STATUS_RED].type = LED_TYPE_STATUS_RED;
        g_blink_threads[LED_TYPE_STATUS_RED].mode = config->red_led.mode;
        g_blink_threads[LED_TYPE_STATUS_RED].brightness = config->red_led.brightness;
        if (config->red_led.mode == LED_MODE_BLINK) {
            g_blink_threads[LED_TYPE_STATUS_RED].blink = config->red_led.blink;
        } else {
            // Breathing mode uses default blink params (not used, but keep struct complete)
            g_blink_threads[LED_TYPE_STATUS_RED].blink.on_ms = LED_BLINK_DEFAULT_ON_MS;
            g_blink_threads[LED_TYPE_STATUS_RED].blink.off_ms = LED_BLINK_DEFAULT_OFF_MS;
        }
        start_blink_thread(&g_blink_threads[LED_TYPE_STATUS_RED]);
    } else {
        led_set_hardware(LED_TYPE_STATUS_RED, config->red_led.mode, 
                        config->red_led.brightness);
    }

    // Apply blue LED configuration
    if (config->blue_led.mode == LED_MODE_BLINK || config->blue_led.mode == LED_MODE_BREATHE) {
        g_blink_threads[LED_TYPE_STATUS_BLUE].type = LED_TYPE_STATUS_BLUE;
        g_blink_threads[LED_TYPE_STATUS_BLUE].mode = config->blue_led.mode;
        g_blink_threads[LED_TYPE_STATUS_BLUE].brightness = config->blue_led.brightness;
        if (config->blue_led.mode == LED_MODE_BLINK) {
            g_blink_threads[LED_TYPE_STATUS_BLUE].blink = config->blue_led.blink;
        } else {
            // Breathing mode uses default blink params
            g_blink_threads[LED_TYPE_STATUS_BLUE].blink.on_ms = LED_BLINK_DEFAULT_ON_MS;
            g_blink_threads[LED_TYPE_STATUS_BLUE].blink.off_ms = LED_BLINK_DEFAULT_OFF_MS;
        }
        start_blink_thread(&g_blink_threads[LED_TYPE_STATUS_BLUE]);
    } else {
        led_set_hardware(LED_TYPE_STATUS_BLUE, config->blue_led.mode, 
                        config->blue_led.brightness);
    }
}

/**
 * @brief Update active scene based on priority.
 * @details Finds highest priority active scene and applies its configuration.
 */
static void update_active_scene(void)
{
    scene_entry_t *active = find_highest_priority_scene();
    
    // Stop all blink threads
    stop_all_blink_threads();
    
    if (active) {
        apply_scene_config(&active->config);
    } else {
        // No active scene, turn off all LEDs
        led_set_hardware(LED_TYPE_STATUS_RED, LED_MODE_OFF, 0);
        led_set_hardware(LED_TYPE_STATUS_BLUE, LED_MODE_OFF, 0);
    }
}

/* ============================================================================
 * Public Interface Implementation
 * ============================================================================ */

/**
 * @brief Initialize the LED manager module.
 * @details Initializes hardware LED module and device, prepares scene and blink
 *          thread management structures. Must be called before using other LED
 *          manager functions.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_init(void)
{
    int ret;

    pthread_mutex_lock(&g_mutex);

    if (g_initialized) {
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_OK;
    }

    /* Initialize hardware LED module */
    ret = hw_led_module_init();
    if (ret != 0) {
        log_error("LED hardware module init failed: ret=%d", ret);
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_DEVICE_NOT_AVAILABLE;
    }

    /* Get LED hardware module */
    ret = hw_get_module(LED_HARDWARE_MODULE_ID, &g_led_module);
    if (ret != 0 || g_led_module == NULL) {
        log_error("LED hardware module get failed: ret=%d", ret);
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_DEVICE_NOT_AVAILABLE;
    }

    /* Open LED device */
    ret = g_led_module->methods->open(g_led_module, "led", &g_led_device);
    if (ret != 0 || g_led_device == NULL) {
        log_error("LED device open failed: ret=%d", ret);
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_DEVICE_NOT_AVAILABLE;
    }

    /* Initialize scene table */
    memset(g_scenes, 0, sizeof(g_scenes));
    memset(g_blink_threads, 0, sizeof(g_blink_threads));

    g_initialized = 1;
    log_info("LED manager initialized");

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Deinitialize the LED manager module.
 * @details Stops all blink threads, turns off all LEDs, and releases hardware
 *          resources. Should be called during system shutdown.
 */
void led_manager_deinit(void)
{
    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        pthread_mutex_unlock(&g_mutex);
        return;
    }

    // Stop all blink threads
    stop_all_blink_threads();

    // Turn off all LEDs
    led_set_hardware(LED_TYPE_STATUS_RED, LED_MODE_OFF, 0);
    led_set_hardware(LED_TYPE_STATUS_BLUE, LED_MODE_OFF, 0);
    led_set_hardware(LED_TYPE_IR, LED_MODE_OFF, 0);
    led_set_hardware(LED_TYPE_PILOT, LED_MODE_OFF, 0);

    // Close hardware device
    if (g_led_device) {
        g_led_device->close(g_led_device);
        g_led_device = NULL;
    }

    g_led_module = NULL;
    g_initialized = 0;

    log_info("LED manager deinitialized");

    pthread_mutex_unlock(&g_mutex);
}

/**
 * @brief Set LED scene configuration.
 * @details Registers or updates a scene configuration. If the scene has higher
 *          priority than current active scene, it becomes active immediately.
 * @param config  Pointer to scene configuration structure.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_set_scene(const led_scene_config_t *config)
{
    scene_entry_t *entry;

    if (!config) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    if (config->scene >= LED_SCENE_MAX) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    entry = find_scene(config->scene);
    if (!entry) {
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_LED_NOT_FOUND;
    }

    /* Update scene configuration */
    memcpy(&entry->config, config, sizeof(led_scene_config_t));
    entry->registered = true;

    /* Update active scene */
    update_active_scene();

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Clear a registered LED scene.
 * @details Unregisters the scene and deactivates it. If the scene was active,
 *          the next highest priority scene becomes active.
 * @param scene  Scene identifier to clear.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_clear_scene(led_scene_t scene)
{
    scene_entry_t *entry;

    if (scene >= LED_SCENE_MAX) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    entry = find_scene(scene);
    if (!entry || !entry->registered) {
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_FOUND;
    }

    /* Clear scene */
    entry->registered = false;
    entry->config.active = false;

    /* Update active scene */
    update_active_scene();

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Get the currently active LED scene.
 * @details Returns the scene with highest priority among all active scenes.
 * @param scene  Output pointer to store the active scene identifier.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_get_active_scene(led_scene_t *scene)
{
    scene_entry_t *active;

    if (!scene) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    active = find_highest_priority_scene();
    if (active) {
        *scene = active->config.scene;
    } else {
        *scene = LED_SCENE_MAX;  /* No active scene */
    }

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Set LED state directly.
 * @details Controls a specific LED with given mode and brightness. For blink
 *          or breathing modes, automatically starts the corresponding thread.
 * @param type        LED type identifier.
 * @param mode        LED operation mode (off/on/blink/breathe).
 * @param brightness  Brightness level (0-255).
 * @return 0 on success, negative error code on failure.
 */
int led_manager_set_led(led_type_t type, led_mode_t mode, uint32_t brightness)
{
    if (type >= LED_TYPE_MAX) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    /* Stop blink thread for this LED */
    if (g_blink_threads[type].running) {
        g_blink_threads[type].running = 0;
        if (g_blink_threads[type].thread_handle != 0) {
            thread_destroy(g_blink_threads[type].thread_handle);
            g_blink_threads[type].thread_handle = 0;
        }
    }

    /* Set LED state */
    int ret = led_set_hardware(type, mode, brightness);
    if (ret != 0) {
        log_error("LED set hardware failed: type=%d, mode=%d, ret=%d", type, mode, ret);
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_IO;
    }

    /* Start thread if blink or breathing mode */
    if (mode == LED_MODE_BLINK || mode == LED_MODE_BREATHE) {
        g_blink_threads[type].type = type;
        g_blink_threads[type].mode = mode;
        g_blink_threads[type].brightness = brightness;
        if (mode == LED_MODE_BLINK) {
            g_blink_threads[type].blink.on_ms = LED_BLINK_DEFAULT_ON_MS;
            g_blink_threads[type].blink.off_ms = LED_BLINK_DEFAULT_OFF_MS;
        } else {
            /* Breathing mode uses default blink params */
            g_blink_threads[type].blink.on_ms = LED_BLINK_DEFAULT_ON_MS;
            g_blink_threads[type].blink.off_ms = LED_BLINK_DEFAULT_OFF_MS;
        }
        ret = start_blink_thread(&g_blink_threads[type]);
        if (ret != 0) {
            log_error("LED blink thread start failed: type=%d", type);
            pthread_mutex_unlock(&g_mutex);
            return DEVICE_ERROR_OPERATION_FAILED;
        }
    }

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Set LED blink timing parameters.
 * @details Updates blink on/off duration for an LED that is already in blink mode.
 *          Restarts the blink thread to apply new parameters.
 * @param type    LED type identifier.
 * @param on_ms   Blink on duration in milliseconds.
 * @param off_ms  Blink off duration in milliseconds.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_set_blink(led_type_t type, uint32_t on_ms, uint32_t off_ms)
{
    if (type >= LED_TYPE_MAX) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    if (g_blink_threads[type].mode != LED_MODE_BLINK) {
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_INVALID_STATE;  /* LED not in blink mode */
    }

    /* Update blink parameters */
    g_blink_threads[type].blink.on_ms = on_ms ? on_ms : LED_BLINK_DEFAULT_ON_MS;
    g_blink_threads[type].blink.off_ms = off_ms ? off_ms : LED_BLINK_DEFAULT_OFF_MS;

    /* Restart blink thread to apply new parameters */
    start_blink_thread(&g_blink_threads[type]);

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/**
 * @brief Get LED current state.
 * @details Retrieves the current mode and brightness of a specific LED.
 * @param type        LED type identifier.
 * @param mode        Output pointer to store LED mode.
 * @param brightness  Output pointer to store brightness level.
 * @return 0 on success, negative error code on failure.
 */
int led_manager_get_led(led_type_t type, led_mode_t *mode, uint32_t *brightness)
{
    if (type >= LED_TYPE_MAX || !mode || !brightness) {
        return DEVICE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&g_mutex);

    if (!g_initialized) {
        log_error("LED manager not initialized");
        pthread_mutex_unlock(&g_mutex);
        return DEVICE_ERROR_NOT_INIT;
    }

    /* Get state from blink thread data structure */
    if (g_blink_threads[type].running) {
        *mode = g_blink_threads[type].mode;
        *brightness = g_blink_threads[type].brightness;
    } else {
        /* Get state from hardware */
        struct led_device *led_dev = (struct led_device *)g_led_device;
        const char *name = led_type_to_name(type);
        uint32_t state = 0;

        if (name && led_dev) {
            led_dev->get_state(led_dev, name, &state);
            *mode = state ? LED_MODE_ON : LED_MODE_OFF;
            *brightness = state ? LED_BRIGHTNESS_MAX : 0;
        } else {
            *mode = LED_MODE_OFF;
            *brightness = 0;
        }
    }

    pthread_mutex_unlock(&g_mutex);
    return DEVICE_OK;
}

/* ============================================================================
 * Device Ops Implementation
 * ============================================================================ */

/**
 * @brief LED Manager operations structure instance.
 */
static led_ops_t g_led_ops = {
    .init = led_manager_init,
    .deinit = led_manager_deinit,
    .set_scene = led_manager_set_scene,
    .clear_scene = led_manager_clear_scene,
    .get_active_scene = led_manager_get_active_scene,
    .set_led = led_manager_set_led,
    .set_blink = led_manager_set_blink,
    .get_led = led_manager_get_led,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Get LED Manager operations.
 * @return LED operations pointer.
 */
led_ops_t *led_get_ops(void)
{
    return &g_led_ops;
}
