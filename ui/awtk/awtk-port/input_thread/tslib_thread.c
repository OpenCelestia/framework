/**
 * File:   tslib_thread.c
 * Author: AWTK Develop Team
 * Brief:  thread to handle touch screen events
 *
 * Copyright (c) 2018 - 2020  Guangzhou ZHIYUAN Electronics Co.,Ltd.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * License file for more details.
 *
 */

/**
 * History:
 * ================================================================
 * 2018-09-07 Li XianJing <xianjimli@hotmail.com> created
 *
 */

#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "tslib.h"
#include "tkc/mem.h"
#include "base/keys.h"
#include "tkc/thread.h"
#include "tslib_thread.h"
#include "tkc/utils.h"
#include "ak_thread.h"

typedef struct _run_info_t {
  int32_t max_x;
  int32_t max_y;
  struct tsdev* ts;
  void* dispatch_ctx;
  char* filename;
  input_dispatch_t dispatch;

  event_queue_req_t req;
} run_info_t;

static int32_t last_x = 0;
static int32_t last_y = 0;
#define MOVE_POINTER 5

static int touch_status = 0;



char get_touch_status(void )
{
	return touch_status;
}

static ret_t tslib_dispatch(run_info_t* info) {
  ret_t ret = info->dispatch(info->dispatch_ctx, &(info->req), "tslib");
  info->req.event.type = EVT_NONE;

  return ret;
}

static ret_t tslib_dispatch_one_event(run_info_t* info) {
  struct ts_sample e = {0};
  int ret = -1;

  if (info->ts != NULL) {
    ret = ts_read(info->ts, &e, 1); // 有触摸动作时返回1，没有触摸动作时，一直等待不返回，有错误时返回0
  }

  event_queue_req_t* req = &(info->req);

  if (ret == 0) {
    if (access(info->filename, R_OK) != 0) {   // 如果设备节点异常，比如卸载了ko驱动
      if (info->ts != NULL) {
        ts_close(info->ts);
        info->ts = NULL;
      }
    }
    return RET_OK;
  } else if (ret < 0) {
    sleep(2);

    if (access(info->filename, R_OK) == 0) {
      if (info->ts != NULL) {
        ts_close(info->ts);
      }
      info->ts = ts_open(info->filename, 0);
      return_value_if_fail(info->ts != NULL, RET_OK);
      ts_config(info->ts);

      if (info->ts == NULL) {
        log_debug("%s:%d: open tslib failed, filename=%s\n", __func__, __LINE__, info->filename);
        perror("print tslib: ");
      } else {
        log_debug("%s:%d: open tslib successful, filename=%s\n", __func__, __LINE__,
                  info->filename);
      }
    }

    return RET_OK;
  }

  req->event.type = EVT_NONE;
/* 这里坐标转换的基础是tslib的零点与lcd的显示零点重合，如果两个零点不重合，则转换规格需要根据实际情况调整*/
#if(USE_LCD_ROTATE_90)
  req->pointer_event.x = e.y;
  req->pointer_event.y = info->max_y - e.x;
#elif(USE_LCD_ROTATE_180)
  req->pointer_event.x =info->max_x - e.x;
  req->pointer_event.y =info->max_y - e.y;
#elif(USE_LCD_ROTATE_270)
  req->pointer_event.x = info->max_x - e.y;
  req->pointer_event.y = e.x;
#else
  req->pointer_event.x = e.x;
  req->pointer_event.y = e.y;
#endif /*USE_LCD_ROTATE_x */



  if (e.pressure > 0) {
    if (req->pointer_event.pressed) {
      req->event.type = EVT_POINTER_MOVE;
    } else {
      req->event.type = EVT_POINTER_DOWN;
      req->pointer_event.pressed = TRUE;
      touch_status = 1;
    }
  } else {
    if (req->pointer_event.pressed) {
      req->event.type = EVT_POINTER_UP;
      touch_status = 0;
    }
    req->pointer_event.pressed = FALSE;
  }


#if 0
  if(ts_touch_time_id == 0)
  {
      ts_touch_time_id = timer_add(updata_touch_status, win, 500);
  }
  else
  {
	  timer_modify(ts_touch_time_id, 500);
  }
#endif
#if 1  //添加小范围移动手指时不上报消息
  int move_step_x,move_step_y;
  move_step_x = req->pointer_event.x - last_x;
  move_step_y = req->pointer_event.y - last_y;

  if(move_step_x < 0) move_step_x = 0 - move_step_x;
  if(move_step_y < 0) move_step_y = 0 - move_step_y;


  if(req->event.type == EVT_POINTER_MOVE)
  {
	if((move_step_x + move_step_y) < MOVE_POINTER)
	{
        return RET_OK;
	}
  }

  last_x = req->pointer_event.x;
  last_y = req->pointer_event.y;
#endif
  log_debug("%s%d: e.pressure=%d x=%d y=%d ret=%d\n", __func__, __LINE__, e.pressure, e.x, e.y,
          ret);
  return tslib_dispatch(info);
}

void* tslib_run(void* ctx) {

  ak_thread_set_name("tslib_run");
  run_info_t info = *(run_info_t*)ctx;
  if (info.ts == NULL) {
    log_debug("%s:%d: open tslib failed, filename=%s\n", __func__, __LINE__, info.filename);
  } else {
    log_debug("%s:%d: open tslib successful, filename=%s\n", __func__, __LINE__, info.filename);
  }

  TKMEM_FREE(ctx);
  while (tslib_dispatch_one_event(&info) == RET_OK)
    ;
  ts_close(info.ts);
  TKMEM_FREE(info.filename);

  return NULL;
}

static run_info_t* info_dup(run_info_t* info) {
  run_info_t* new_info = TKMEM_ZALLOC(run_info_t);

  *new_info = *info;

  return new_info;
}

tk_thread_t* tslib_thread_run(const char* filename, input_dispatch_t dispatch, void* ctx,
                              int32_t max_x, int32_t max_y) {
  run_info_t info;
  tk_thread_t* thread = NULL;
  return_value_if_fail(filename != NULL && dispatch != NULL, NULL);

  memset(&info, 0x00, sizeof(info));

  info.max_x = max_x;
  info.max_y = max_y;
  info.dispatch_ctx = ctx;
  info.dispatch = dispatch;
  info.ts = ts_open(filename, 0);
  info.filename = tk_strdup(filename);

  if (info.ts != NULL) {
    ts_config(info.ts);
  }

  thread = tk_thread_create(tslib_run, info_dup(&info));
  if (thread != NULL) {
    tk_thread_start(thread);
  } else {
    ts_close(info.ts);
    TKMEM_FREE(info.filename);
  }

  return thread;
}
