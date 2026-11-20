// SPDX-License-Identifier: Apache-2.0
/**
 * Copyright (C) 2024 Anyka(GuangZhou) Microelectronics Co., Ltd.
 * @DATE     2024-07-03
 * @VERSION  1.0
*/

/*********************
 *      INCLUDES
 *********************/

#include "lv_draw_anyka.h"
#include "lv_draw_buf_anyka.h"
#include "lv_draw_utils_anyka.h"

#include <stddef.h>
#include <stdio.h>

#include "system_pixel_format.h"
#include "bitmap.h"

#include "lv_draw_image_anyka.h"
#include "lv_draw_fill_anyka.h"
#include "lv_draw_layer_anyka.h"

#if LV_USE_PARALLEL_DRAW_DEBUG
    #include "src/core/lv_global.h"
#endif

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#include "src/misc/lv_area_private.h"
#endif

/*********************
 *      DEFINES
 *********************/

#define LV_DRAW_UNIT_ID_ANYKA 8

/* Software draw unit id (see third_party lvgl src/draw/sw/lv_draw_sw.c: DRAW_UNIT_ID_SW).
 * When the anyka (GPU) unit cannot handle a task (e.g. an image whose decoded buffer has
 * no DMA physical address), the task is handed back to the software unit for rendering. */
#define LV_DRAW_UNIT_ID_SW_FALLBACK 1

/**********************
 *      TYPEDEFS
 **********************/

/**********************
 *  STATIC PROTOTYPES
 **********************/

/*
 * Evaluate a task and set the score and preferred for anyka draw unit.
 * Return 1 if task is preferred, 0 otherwise (task is not supported).
 */
static int32_t lv_draw_evaluate_anyka(lv_draw_unit_t * unit, lv_draw_task_t * task);

/*
 * Dispatch a task to the draw unit.
 * Return 1 if task was dispatched, 0 otherwise (task not supported).
 */
static int32_t lv_draw_dispatch_anyka(lv_draw_unit_t * draw_unit, lv_layer_t * layer);

/*
 * Delete the draw unit.
 */
static int32_t lv_draw_delete_anyka(lv_draw_unit_t * draw_unit);

#if LV_USE_OS
    static void lv_draw_render_thread_cb(void * ptr);
#endif

static int32_t lv_draw_execute_drawing(lv_draw_unit_anyka_t * u);

/**********************
 *  STATIC PROTOTYPES
 **********************/

/**********************
 *  STATIC VARIABLES
 **********************/

#if LV_USE_PARALLEL_DRAW_DEBUG
    #define _draw_info LV_GLOBAL_DEFAULT()->draw_info
#endif

/**********************
 *      MACROS
 **********************/

/**********************
 *   GLOBAL FUNCTIONS
 **********************/
 #include "log.h"
#define LOG_TAG "lv draw"
void lv_draw_init_anyka(void)
{
    lv_draw_buf_init_handlers_anyka();

    lv_draw_unit_anyka_t * unit = lv_draw_create_unit(sizeof(lv_draw_unit_anyka_t));
    unit->base_unit.evaluate_cb = lv_draw_evaluate_anyka;
    unit->base_unit.dispatch_cb = lv_draw_dispatch_anyka;

    unit->base_unit.delete_cb = LV_USE_OS ? lv_draw_delete_anyka : NULL;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    unit->base_unit.name = "Anyka";
#else
    unit->idx = 0;
#endif

#if LV_USE_OS
    lv_thread_init(&unit->thread, LV_THREAD_PRIO_HIGH, lv_draw_render_thread_cb, 16 * 1024, unit);
#endif
}

/**********************
 *   STATIC FUNCTIONS
 **********************/

static int32_t lv_draw_evaluate_anyka(lv_draw_unit_t * unit, lv_draw_task_t * task)
{
    switch (task->type)
    {
        case LV_DRAW_TASK_TYPE_FILL:
        {
            if (true != lv_draw_fill_evaluate(unit, task))
                return 0;
        }
            break;

        case LV_DRAW_TASK_TYPE_LAYER:
        {
            if (true != lv_draw_layer_evaluate(unit, task))
                return 0;
        }
            break;

        case LV_DRAW_TASK_TYPE_IMAGE:
        {
            if (true != lv_draw_image_evaluate(unit, task))
                return 0;
        }
            break;

        default:
            return 0;
    }

    if (task->preference_score > 70)
    {
        task->preference_score = 70;
        task->preferred_draw_unit_id = LV_DRAW_UNIT_ID_ANYKA;
    }

    return 1;
}

static int32_t lv_draw_dispatch_anyka(lv_draw_unit_t * draw_unit, lv_layer_t * layer)
{
    lv_draw_unit_anyka_t * unit = (lv_draw_unit_anyka_t *) draw_unit;

    /* Return immediately if it's busy with draw task. */
    if ((NULL == unit) || unit->task_act)
        return 0;

    /* Try to get an ready to draw. */
    lv_draw_task_t * task = NULL;
    task = lv_draw_get_next_available_task(layer, NULL, LV_DRAW_UNIT_ID_ANYKA);

    if (task == NULL || task->preferred_draw_unit_id != LV_DRAW_UNIT_ID_ANYKA)
        return -1;

    void * buf = lv_draw_layer_alloc_buf(layer);

    if(buf == NULL)
        return -1;

    task->state = LV_DRAW_TASK_STATE_IN_PROGRESS;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
#else
    unit->base_unit.target_layer = layer;
    unit->base_unit.clip_area = &task->clip_area;
#endif
    unit->task_act = task;

    int32_t ret = 1;

#if LV_USE_OS
    /* Let the render thread work. */
    if(unit->inited)
        lv_thread_sync_signal(&unit->sync);
#else

    ret = lv_draw_execute_drawing(unit);

    if (ret < 0) {
        /* GPU unit declined/failed (e.g. non-DMA decoded image). Hand the task back to
         * the software unit instead of marking it READY, otherwise it is silently dropped
         * and nothing is drawn (blank icons). */
        unit->task_act->preferred_draw_unit_id = LV_DRAW_UNIT_ID_SW_FALLBACK;
        unit->task_act->state = LV_DRAW_TASK_STATE_QUEUED;
    } else {
        unit->task_act->state = LV_DRAW_TASK_STATE_READY;
    }
    unit->task_act = NULL;

    /* The draw unit is free now. Request a new dispatching as it can get a new task. */
    lv_draw_dispatch_request();
#endif

    return ret;
}

static int32_t lv_draw_delete_anyka(lv_draw_unit_t * draw_unit)
{
#if LV_USE_OS
    lv_draw_unit_anyka_t * unit = (lv_draw_unit_anyka_t *) draw_unit;

    LV_LOG_INFO("Cancel draw thread of anyka.");
    unit->exit_status = true;

    if(unit->inited)
        lv_thread_sync_signal(&unit->sync);

    lv_result_t res = lv_thread_delete(&unit->thread);

    return res;
#else
    LV_UNUSED(draw_unit);

    return 0;
#endif
}

static int32_t lv_draw_execute_drawing(lv_draw_unit_anyka_t * u)
{
    lv_draw_task_t * task = u->task_act;
    lv_draw_unit_t * unit = (lv_draw_unit_t *)u;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    lv_layer_t * layer = task->target_layer;
#else
    lv_layer_t * layer = unit->target_layer;
#endif

    lv_draw_buf_t * draw_buf = layer->draw_buf;

    int32_t ret = -1;

    lv_area_t draw_area;

#if ((LVGL_VERSION_MAJOR == 9) && (LVGL_VERSION_MINOR >= 2))
    if(!lv_area_intersect(&draw_area, &task->area, &(task->clip_area)))
#else
    if(!_lv_area_intersect(&draw_area, &task->area, unit->clip_area))
#endif
        return 1; /*Fully clipped, nothing to do — treat as success, no SW fallback needed*/

    /* Make area relative to the buffer */
    lv_area_move(&draw_area, -layer->buf_area.x1, -layer->buf_area.y1);

    /* Invalidate only the drawing area */
    lv_draw_buf_invalidate_cache(draw_buf, &draw_area);

    switch(task->type) {
        case LV_DRAW_TASK_TYPE_FILL:
            ret = lv_draw_fill_anyka(unit, task->draw_dsc, &task->area);
            break;
        case LV_DRAW_TASK_TYPE_IMAGE:
            ret = lv_draw_decode_image_anyka(unit, task->draw_dsc, &task->area);
            break;
        case LV_DRAW_TASK_TYPE_LAYER:
            ret = lv_draw_layer_anyka(unit, task->draw_dsc, &task->area);
            break;
        default:
            break;
    }

    if (ret >= 0)
        ret = 1;

    return ret;
}

#if LV_USE_OS
static void lv_draw_render_thread_cb(void * ptr)
{
    lv_draw_unit_anyka_t * u = ptr;

    lv_thread_sync_init(&u->sync);
    u->inited = true;

    while(1) {
        /* Wait for sync if there is no task set. */
        while(u->task_act == NULL) {
            if(u->exit_status)
                break;

            lv_thread_sync_wait(&u->sync);
        }

        if(u->exit_status) {
            LV_LOG_INFO("[anyka] Ready to exit draw thread.");
            break;
        }

        int32_t exec_ret = lv_draw_execute_drawing(u);

        /* Signal the ready state to dispatcher — unless the GPU unit could not handle the
         * task (e.g. an image whose decoded buffer has no DMA physical address). In that
         * case hand it back to the software unit so it gets rendered instead of dropped
         * (blank icons). */
        if (exec_ret < 0) {
            u->task_act->preferred_draw_unit_id = LV_DRAW_UNIT_ID_SW_FALLBACK;
            u->task_act->state = LV_DRAW_TASK_STATE_QUEUED;
        } else {
            u->task_act->state = LV_DRAW_TASK_STATE_READY;
        }

        /* Cleanup. */
        u->task_act = NULL;

        /* The draw unit is free now. Request a new dispatching as it can get a new task. */
        lv_draw_dispatch_request();
    }

    u->inited = false;
    lv_thread_sync_delete(&u->sync);
    LV_LOG_INFO("[anyka] Exit draw thread.");
}
#endif
