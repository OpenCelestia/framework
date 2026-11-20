/**
 * File:   input_thread.c
 * Author: AWTK Develop Team
 * Brief:  thread to read /dev/input/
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
//#include <linux/input.h>
#include "tkc/mem.h"
//#include "base/keys.h"
#include "tkc/thread.h"
#include "ts_input_thread.h"
#include "tkc/utils.h"

#include "ak_thread.h"

#ifndef EV_SYN
#define EV_SYN 0x00
#endif /*EV_SYN*/

#ifndef ABS_MT_SLOT
#define ABS_MT_SLOT 0x2f
#endif /*ABS_MT_SLOT*/

#ifndef ABS_MT_PRESSURE
#define ABS_MT_PRESSURE 0x3a
#endif /*ABS_MT_PRESSURE*/


#define TP_EVENT_NONE           0
#define TP_EVENT_DOWN           1
#define TP_EVENT_MOVE           2
#define TP_EVENT_STAY           3
#define TP_EVENT_UP             4
#define TP_EVENT_RELEASE        5


struct ts_report
{
    unsigned long point_id;     //point id
    unsigned long event_id;     //event id: 0 none, 1 down, 2 move, 3 stay, 4 up
    unsigned long pressure;     //point id
    unsigned long xpos;         //x position
    unsigned long ypos;         //y position
};


typedef struct _run_info_t {
  int fd;
  int32_t max_x;
  int32_t max_y;
  void* dispatch_ctx;
  char* filename;
  input_dispatch_t dispatch;

  bool_t pressed;
  event_queue_req_t req;
} run_info_t;

/*
static const int32_t s_key_map[0x100] = {[KEY_1] = TK_KEY_1,
                                         [KEY_2] = TK_KEY_2,
                                         [KEY_3] = TK_KEY_3,
                                         [KEY_4] = TK_KEY_4,
                                         [KEY_5] = TK_KEY_5,
                                         [KEY_6] = TK_KEY_6,
                                         [KEY_7] = TK_KEY_7,
                                         [KEY_8] = TK_KEY_8,
                                         [KEY_9] = TK_KEY_9,
                                         [KEY_0] = TK_KEY_0,
                                         [KEY_A] = TK_KEY_a,
                                         [KEY_B] = TK_KEY_b,
                                         [KEY_C] = TK_KEY_c,
                                         [KEY_D] = TK_KEY_d,
                                         [KEY_E] = TK_KEY_e,
                                         [KEY_F] = TK_KEY_f,
                                         [KEY_G] = TK_KEY_g,
                                         [KEY_H] = TK_KEY_h,
                                         [KEY_I] = TK_KEY_i,
                                         [KEY_J] = TK_KEY_j,
                                         [KEY_K] = TK_KEY_k,
                                         [KEY_L] = TK_KEY_l,
                                         [KEY_M] = TK_KEY_m,
                                         [KEY_N] = TK_KEY_n,
                                         [KEY_O] = TK_KEY_o,
                                         [KEY_P] = TK_KEY_p,
                                         [KEY_Q] = TK_KEY_q,
                                         [KEY_R] = TK_KEY_r,
                                         [KEY_S] = TK_KEY_s,
                                         [KEY_T] = TK_KEY_t,
                                         [KEY_U] = TK_KEY_u,
                                         [KEY_V] = TK_KEY_v,
                                         [KEY_W] = TK_KEY_w,
                                         [KEY_X] = TK_KEY_x,
                                         [KEY_Y] = TK_KEY_y,
                                         [KEY_Z] = TK_KEY_z,
                                         [KEY_RIGHTCTRL] = TK_KEY_RCTRL,
                                         [KEY_RIGHTALT] = TK_KEY_RALT,
                                         [KEY_HOME] = TK_KEY_HOME,
                                         [KEY_UP] = TK_KEY_UP,
                                         [KEY_PAGEUP] = TK_KEY_PAGEUP,
                                         [KEY_LEFT] = TK_KEY_LEFT,
                                         [KEY_RIGHT] = TK_KEY_RIGHT,
                                         [KEY_END] = TK_KEY_END,
                                         [KEY_DOWN] = TK_KEY_DOWN,
                                         [KEY_PAGEDOWN] = TK_KEY_PAGEDOWN,
                                         [KEY_INSERT] = TK_KEY_INSERT,
                                         [KEY_DELETE] = TK_KEY_DELETE,
                                         [KEY_F1] = TK_KEY_F1,
                                         [KEY_F2] = TK_KEY_F2,
                                         [KEY_F3] = TK_KEY_F3,
                                         [KEY_F4] = TK_KEY_F4,
                                         [KEY_F5] = TK_KEY_F5,
                                         [KEY_F6] = TK_KEY_F6,
                                         [KEY_F7] = TK_KEY_F7,
                                         [KEY_F8] = TK_KEY_F8,
                                         [KEY_F9] = TK_KEY_F9,
                                         [KEY_F10] = TK_KEY_F10,
                                         [KEY_F11] = TK_KEY_F11,
                                         [KEY_F12] = TK_KEY_F12,
                                         [KEY_COMMA] = TK_KEY_COMMA,
                                         [KEY_DOT] = TK_KEY_DOT,
                                         [KEY_SLASH] = TK_KEY_SLASH,
                                         [KEY_RIGHTSHIFT] = TK_KEY_RSHIFT,
                                         [KEY_LEFTALT] = TK_KEY_LALT,
                                         [KEY_SPACE] = TK_KEY_SPACE,
                                         [KEY_CAPSLOCK] = TK_KEY_CAPSLOCK,
                                         [KEY_SEMICOLON] = TK_KEY_SEMICOLON,
                                         [KEY_LEFTSHIFT] = TK_KEY_LSHIFT,
                                         [KEY_BACKSLASH] = TK_KEY_BACKSLASH,
                                         [KEY_LEFTBRACE] = TK_KEY_LEFTBRACE,
                                         [KEY_RIGHTBRACE] = TK_KEY_RIGHTBRACE,
                                         //[KEY_ENTER] = TK_KEY_ENTER,
                                         [KEY_LEFTCTRL] = TK_KEY_LCTRL,
                                         [KEY_MINUS] = TK_KEY_MINUS,
                                         [KEY_EQUAL] = TK_KEY_EQUAL,
                                         [KEY_BACKSPACE] = TK_KEY_BACKSPACE,
                                         [KEY_TAB] = TK_KEY_TAB,
                                         [KEY_ESC] = TK_KEY_ESCAPE};

static int32_t map_key(uint8_t code) {
  return s_key_map[code];
}
*/

static ret_t input_dispatch(run_info_t* info) {
  ret_t ret = info->dispatch(info->dispatch_ctx, &(info->req), "input");
  info->req.event.type = EVT_NONE;

  return ret;
}

static ret_t input_dispatch_one_event(run_info_t* info) {
  int ret = 0;
  //struct input_event e;
  event_queue_req_t* req = &(info->req);
  struct ts_report report = {0};
  unsigned long tmp = 0;
  int state = 0;

  if (info->fd < 0)
    ret = -1;
  else
    ret = read(info->fd, &report, sizeof(struct ts_report));

  if (sizeof(struct ts_report) == ret)
  {
#if (USE_LCD_ROTATE_90 )
      tmp = report.xpos;
      report.xpos = report.ypos;
      report.ypos = info->max_y - tmp;
#elif (USE_LCD_ROTATE_180)
      report.xpos = info->max_x - report.xpos;
      report.ypos = info->max_y - report.ypos;
#elif (USE_LCD_ROTATE_270)
      tmp = report.xpos;
      report.xpos = info->max_x - report.ypos;
      report.ypos = tmp;
#endif

      if ((report.event_id == TP_EVENT_NONE) || (report.event_id == TP_EVENT_UP) || (report.event_id == TP_EVENT_RELEASE))
          state = 0;
      else
          state = 1;

      log_debug("pointer_event: state: %d, max_x: %lu, max_y: %lu, xpos: %lu, ypos: %lu\n", state, info->max_x, info->max_y, report.xpos, report.ypos);

      return main_loop_post_pointer_event(main_loop(), (state ? TRUE : FALSE), report.xpos, report.ypos);
  }

  return RET_OK;
}

static void* input_run(void* ctx) {

  ak_thread_set_name("GuiTsInput");
  run_info_t info = *(run_info_t*)ctx;

  if (info.fd < 0) {
    log_debug("%s:%d: open touch device failed, fd=%d, filename=%s\n", __func__, __LINE__, info.fd,
              info.filename);
  } else {
    log_debug("%s:%d: open touch device successful, fd=%d, filename=%s\n", __func__, __LINE__, info.fd,
              info.filename);
  }

  TKMEM_FREE(ctx);

  while (1)
  {
      if (RET_OK != input_dispatch_one_event(&info))
          log_error("%s:%s:%d: dispatch input event failed\n", __FILE__, __func__, __LINE__);

      sleep_ms(10);
  }

  close(info.fd);
  TKMEM_FREE(info.filename);

  return NULL;
}

static run_info_t* info_dup(run_info_t* info) {
  run_info_t* new_info = TKMEM_ZALLOC(run_info_t);

  *new_info = *info;

  return new_info;
}

tk_thread_t* ts_input_thread_run(const char* filename, input_dispatch_t dispatch, void* ctx,
                              int32_t max_x, int32_t max_y) {
  run_info_t info;
  tk_thread_t* thread = NULL;
  //return_value_if_fail(filename != NULL && dispatch != NULL, NULL);
  return_value_if_fail(filename != NULL, NULL);

  memset(&info, 0x00, sizeof(info));

  info.max_x = max_x;
  info.max_y = max_y;
  info.dispatch_ctx = ctx;
  info.dispatch = dispatch;
  info.fd = open(filename, O_RDONLY);
  info.filename = tk_strdup(filename);

  thread = tk_thread_create(input_run, info_dup(&info));
  if (thread != NULL) {
    tk_thread_start(thread);
  } else {
    close(info.fd);
    TKMEM_FREE(info.filename);
  }

  return thread;
}
