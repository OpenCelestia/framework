// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/device/power.
 *
 * Power manager implementation.
 * - Provides driver layer suspend/resume adapters and hooks.
 * - Manages power state transitions and wakeup source tracking.
 */

#include <pthread.h>
#include <stdlib.h>

#include "log.h"
#include "device.h"    /* framework/services/device/include/device.h */

#define LOG_TAG "POWER_MANAGER"

/**
 * @brief Power manager hook entry structure.
 */
typedef struct power_manager_hook_entry {
    power_manager_hook_t pre_suspend;              /**< Pre-suspend callback */
    power_manager_hook_t post_resume;              /**< Post-resume callback */
    void *user_data;                               /**< User data passed to callbacks */
    struct power_manager_hook_entry *next;         /**< Next hook entry in list */
} power_manager_hook_entry_t;

static pthread_mutex_t g_power_manager_lock = PTHREAD_MUTEX_INITIALIZER;
static power_manager_hook_entry_t *g_power_manager_hooks = NULL;
static int g_power_manager_initialized = 0;
static int g_power_manager_last_wakeup_source = -1;
static power_manager_suspend_mode_t g_power_manager_last_mode = POWER_MANAGER_SUSPEND_NORMAL;

/**
 * @brief Platform-specific suspend implementation (weak symbol).
 * @param mode  Suspend mode.
 * @return 0 on success, negative error code on failure.
 */
__attribute__((weak)) int power_manager_platform_suspend(power_manager_suspend_mode_t mode)
{
    (void)mode;
    return 0;
}

/**
 * @brief Platform-specific resume implementation (weak symbol).
 * @return 0 on success, negative error code on failure.
 */
__attribute__((weak)) int power_manager_platform_resume(void)
{
    return 0;
}

/**
 * @brief Platform-specific get wakeup source implementation (weak symbol).
 * @param source  Pointer to store wakeup source value.
 * @return 0 on success, negative error code on failure.
 */
__attribute__((weak)) int power_manager_platform_get_wakeup_source(int *source)
{
    if (source) {
        *source = -1;
    }
    return 0;
}

/**
 * @brief Count registered power manager hooks.
 * @return Number of registered hooks.
 */
static size_t power_manager_hook_count(void)
{
    size_t count = 0;
    power_manager_hook_entry_t *node = g_power_manager_hooks;
    while (node) {
        ++count;
        node = node->next;
    }
    return count;
}

/**
 * @brief Collect all registered hooks into an array.
 * @param array  Output array to store hook entries.
 * @param count  Number of hooks to collect.
 */
static void power_manager_collect_hooks(power_manager_hook_entry_t **array, size_t count)
{
    power_manager_hook_entry_t *node = g_power_manager_hooks;
    size_t index = 0;
    while (node && index < count) {
        array[index++] = node;
        node = node->next;
    }
}

/**
 * @brief Initialize power manager.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_init(void)
{
    pthread_mutex_lock(&g_power_manager_lock);
    if (g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return 0;
    }

    g_power_manager_hooks = NULL;
    g_power_manager_last_wakeup_source = -1;
    g_power_manager_last_mode = POWER_MANAGER_SUSPEND_NORMAL;

    g_power_manager_initialized = 1;
    pthread_mutex_unlock(&g_power_manager_lock);
    log_info("power_manager initialized");
    return 0;
}

/**
 * @brief Deinitialize power manager.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_deinit(void)
{
    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return 0;
    }

    power_manager_hook_entry_t *node = g_power_manager_hooks;
    while (node) {
        power_manager_hook_entry_t *next = node->next;
        free(node);
        node = next;
    }
    g_power_manager_hooks = NULL;

    g_power_manager_initialized = 0;
    pthread_mutex_unlock(&g_power_manager_lock);
    log_info("power_manager deinitialized");
    return 0;
}

/**
 * @brief Register a hook to be called before suspend and/or after resume.
 * @param pre_suspend  Callback called before suspend (can be NULL).
 * @param post_resume  Callback called after resume (can be NULL).
 * @param user_data    User data passed to callbacks.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_register_hook(power_manager_hook_t pre_suspend,
                                power_manager_hook_t post_resume,
                                void *user_data)
{
    if (!pre_suspend && !post_resume) {
        return -1;
    }

    power_manager_hook_entry_t *entry = (power_manager_hook_entry_t *)calloc(1, sizeof(power_manager_hook_entry_t));
    if (!entry) {
        return -1;
    }

    entry->pre_suspend = pre_suspend;
    entry->post_resume = post_resume;
    entry->user_data = user_data;

    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        free(entry);
        return -1;
    }

    entry->next = g_power_manager_hooks;
    g_power_manager_hooks = entry;

    pthread_mutex_unlock(&g_power_manager_lock);
    log_info("power_manager: register hook %p/%p", pre_suspend, post_resume);
    return 0;
}

/**
 * @brief Unregister a previously registered hook.
 * @param pre_suspend  Callback that was registered (can be NULL).
 * @param post_resume  Callback that was registered (can be NULL).
 * @param user_data    User data that was registered.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_unregister_hook(power_manager_hook_t pre_suspend,
                                  power_manager_hook_t post_resume,
                                  void *user_data)
{
    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return -1;
    }

    power_manager_hook_entry_t **cursor = &g_power_manager_hooks;
    while (*cursor) {
        if ((*cursor)->pre_suspend == pre_suspend &&
            (*cursor)->post_resume == post_resume &&
            (*cursor)->user_data == user_data) {
            power_manager_hook_entry_t *target = *cursor;
            *cursor = target->next;
            pthread_mutex_unlock(&g_power_manager_lock);
            free(target);
            log_info("power_manager: unregister hook %p/%p", pre_suspend, post_resume);
            return 0;
        }
        cursor = &(*cursor)->next;
    }

    pthread_mutex_unlock(&g_power_manager_lock);
    log_warn("power_manager: hook not found for unregister");
    return -1;
}

/**
 * @brief Suspend system to specified mode.
 * @param mode  Suspend mode (NORMAL or DEEP).
 * @return 0 on success, negative error code on failure.
 */
int power_manager_suspend(power_manager_suspend_mode_t mode)
{
    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return -1;
    }

    size_t count = power_manager_hook_count();
    power_manager_hook_entry_t **hooks = NULL;
    if (count > 0) {
        hooks = (power_manager_hook_entry_t **)malloc(count * sizeof(power_manager_hook_entry_t *));
        if (!hooks) {
            pthread_mutex_unlock(&g_power_manager_lock);
            return -1;
        }
        power_manager_collect_hooks(hooks, count);
    }

    pthread_mutex_unlock(&g_power_manager_lock);

    int ret = 0;
    size_t executed = 0;
    for (size_t i = 0; i < count; ++i) {
        if (hooks[i]->pre_suspend) {
            ret = hooks[i]->pre_suspend(hooks[i]->user_data);
            if (ret != 0) {
                log_error("power_manager: pre_suspend hook fail %d", ret);
                goto rollback;
            }
        }
        ++executed;
    }

    ret = power_manager_platform_suspend(mode);
    if (ret != 0) {
        log_error("power_manager: platform suspend fail %d", ret);
        goto rollback;
    }

    int wake_source = -1;
    if (power_manager_platform_get_wakeup_source(&wake_source) == 0) {
        pthread_mutex_lock(&g_power_manager_lock);
        g_power_manager_last_wakeup_source = wake_source;
        g_power_manager_last_mode = mode;
        pthread_mutex_unlock(&g_power_manager_lock);
    }

    free(hooks);
    return 0;

rollback:
    if (executed > 0) {
        for (size_t i = executed; i > 0; --i) {
            size_t index = i - 1;
            if (hooks[index]->post_resume) {
                int resume_ret = hooks[index]->post_resume(hooks[index]->user_data);
                if (resume_ret != 0) {
                    log_error("power_manager: rollback resume fail %d", resume_ret);
                }
            }
        }
    }
    free(hooks);
    return ret;
}

/**
 * @brief Resume system from suspend.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_resume(void)
{
    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return -1;
    }

    size_t count = power_manager_hook_count();
    power_manager_hook_entry_t **hooks = NULL;
    if (count > 0) {
        hooks = (power_manager_hook_entry_t **)malloc(count * sizeof(power_manager_hook_entry_t *));
        if (!hooks) {
            pthread_mutex_unlock(&g_power_manager_lock);
            return -1;
        }
        power_manager_collect_hooks(hooks, count);
    }

    power_manager_suspend_mode_t last_mode = g_power_manager_last_mode;
    pthread_mutex_unlock(&g_power_manager_lock);

    int ret = power_manager_platform_resume();
    if (ret != 0) {
        log_error("power_manager: platform resume fail %d", ret);
        free(hooks);
        return ret;
    }

    for (size_t i = count; i > 0; --i) {
        size_t index = i - 1;
        if (hooks[index]->post_resume) {
            int hook_ret = hooks[index]->post_resume(hooks[index]->user_data);
            if (hook_ret != 0) {
                log_error("power_manager: post_resume hook fail %d", hook_ret);
            }
        }
    }

    pthread_mutex_lock(&g_power_manager_lock);
    g_power_manager_last_mode = last_mode;
    pthread_mutex_unlock(&g_power_manager_lock);

    free(hooks);
    return 0;
}

/**
 * @brief Get last wakeup source.
 * @param source  Pointer to store wakeup source value.
 * @return 0 on success, negative error code on failure.
 */
int power_manager_get_last_wakeup_source(int *source)
{
    if (!source) {
        return -1;
    }

    pthread_mutex_lock(&g_power_manager_lock);
    if (!g_power_manager_initialized) {
        pthread_mutex_unlock(&g_power_manager_lock);
        return -1;
    }
    *source = g_power_manager_last_wakeup_source;
    pthread_mutex_unlock(&g_power_manager_lock);
    return 0;
}

/* ============================================================================
 * Device Ops Implementation
 * ============================================================================ */

/**
 * @brief Power Manager operations structure instance.
 */
static power_ops_t g_power_ops = {
    .init = power_manager_init,
    .deinit = power_manager_deinit,
    .suspend = power_manager_suspend,
    .resume = power_manager_resume,
    .get_last_wakeup_source = power_manager_get_last_wakeup_source,
    .register_hook = power_manager_register_hook,
    .unregister_hook = power_manager_unregister_hook,
    .reserved = { NULL },  // Initialize reserved space
};

/**
 * @brief Get Power Manager operations.
 * @return Power operations pointer.
 */
power_ops_t *power_get_ops(void)
{
    return &g_power_ops;
}

