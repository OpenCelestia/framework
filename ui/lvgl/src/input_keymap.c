// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 */
#define LOG_TAG "INPUT_KEYMAP"

#include "input_keymap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "dictionary.h"
#include "iniparser.h"
#include "log.h"

typedef struct {
    int back;
    int enter;
    int snap;
    int left;
    int right;
    int call;
    int button_in;
    int loaded;
} input_keymap_t;

static input_keymap_t s_keymap = {
    .back = 158,
    .enter = 116, /* KM01W function key; overridden by settings.json */
    .snap = 90,   /* KM01W snap key → LV_KEY_HOME (not NEXT; NEXT steals focus) */
    .left = 103,
    .right = 108,
    .call = 169,      /* KEY_PHONE */
    .button_in = 148, /* KEY_PROG1 */
    .loaded = 0,
};

static int keymap_read_int(dictionary *ini, const char *key, int default_value)
{
    const char *value;

    if (!ini) {
        return default_value;
    }

    value = iniparser_getstring(ini, key, NULL);
    if (!value || value[0] == '\0') {
        return default_value;
    }
    return iniparser_getint(ini, key, default_value);
}

static int keymap_json_int(cJSON *keys, const char *name, int default_value)
{
    cJSON *item = cJSON_GetObjectItem(keys, name);

    return cJSON_IsNumber(item) ? item->valueint : default_value;
}

static int input_keymap_load_json(const char *path)
{
    FILE *fp;
    long size;
    size_t n;
    char *buf;
    cJSON *root;
    cJSON *input;
    cJSON *keys;

    fp = fopen(path, "rb");
    if (!fp)
        return -1;
    if (fseek(fp, 0, SEEK_END) != 0 || (size = ftell(fp)) <= 0 ||
        size > (1024 * 1024)) {
        fclose(fp);
        return -1;
    }
    rewind(fp);
    buf = (char *)malloc((size_t)size + 1);
    if (!buf) {
        fclose(fp);
        return -1;
    }
    n = fread(buf, 1, (size_t)size, fp);
    fclose(fp);
    buf[n] = '\0';
    root = cJSON_Parse(buf);
    free(buf);
    if (!root)
        return -1;

    input = cJSON_GetObjectItem(root, "input");
    keys = cJSON_IsObject(input) ?
           cJSON_GetObjectItem(input, "keys") : NULL;
    if (!cJSON_IsObject(keys)) {
        cJSON_Delete(root);
        return -1;
    }

    s_keymap.back = keymap_json_int(keys, "back_code", s_keymap.back);
    s_keymap.enter = keymap_json_int(keys, "enter_code", s_keymap.enter);
    s_keymap.snap = keymap_json_int(keys, "snap_code", s_keymap.snap);
    s_keymap.left = keymap_json_int(keys, "left_code", s_keymap.left);
    s_keymap.right = keymap_json_int(keys, "right_code", s_keymap.right);
    s_keymap.call = keymap_json_int(keys, "call_code", s_keymap.call);
    s_keymap.button_in = keymap_json_int(keys, "button_in_code", s_keymap.button_in);
    s_keymap.loaded = 1;
    cJSON_Delete(root);
    return 0;
}

int input_keymap_load(const char *path)
{
    dictionary *ini;

    if (!path || path[0] == '\0') {
        log_warn("input_keymap_load: empty path");
        return -1;
    }

    if (input_keymap_load_json(path) == 0) {
        log_info("keymap loaded from %s input.keys", path);
        return 0;
    }

    /* Compatibility for non-Luna products still shipping [keys] INI files. */
    ini = iniparser_load(path);
    if (!ini) {
        log_warn("input_keymap_load: cannot open %s", path);
        return -1;
    }

    s_keymap.back = keymap_read_int(ini, "keys:back_code", s_keymap.back);
    s_keymap.enter = keymap_read_int(ini, "keys:enter_code", s_keymap.enter);
    s_keymap.snap = keymap_read_int(ini, "keys:snap_code", s_keymap.snap);
    s_keymap.left = keymap_read_int(ini, "keys:left_code", s_keymap.left);
    s_keymap.right = keymap_read_int(ini, "keys:right_code", s_keymap.right);
    s_keymap.call = keymap_read_int(ini, "keys:call_code", s_keymap.call);
    s_keymap.button_in = keymap_read_int(ini, "keys:button_in_code", s_keymap.button_in);
    s_keymap.loaded = 1;

    iniparser_freedict(ini);
    log_info("keymap loaded from %s", path);
    return 0;
}

int input_keymap_get_code(const char *name, int default_code)
{
    if (!name) {
        return default_code;
    }

    if (strcmp(name, "back") == 0) {
        return s_keymap.back;
    }
    if (strcmp(name, "enter") == 0) {
        return s_keymap.enter;
    }
    if (strcmp(name, "snap") == 0) {
        return s_keymap.snap;
    }
    if (strcmp(name, "left") == 0) {
        return s_keymap.left;
    }
    if (strcmp(name, "right") == 0) {
        return s_keymap.right;
    }
    if (strcmp(name, "call") == 0) {
        return s_keymap.call;
    }
    if (strcmp(name, "button_in") == 0) {
        return s_keymap.button_in;
    }

    return default_code;
}
