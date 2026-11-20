// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2026 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * Background repair of incomplete dashcam/recorder MP4s (P1: timeout,
 * stats, orphan cleanup, yield sleep, pending re-kick).
 */
#define LOG_TAG "RECORD_REPAIR"

#include "multimedia.h"
#include "mp4_std_mux.h"
#include "mp4_idxbin.h"
#include "log.h"

#include <dirent.h>
#include <pthread.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

#define REPAIR_PATH_MAX       420
#define REPAIR_DEFAULT_MS     12000
#define REPAIR_IDLE_SLEEP_US  5000
#define REPAIR_BUSY_SLEEP_US  15000  /* when exclude set: recording active */

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t s_thread;
static int s_thread_running;
static int s_thread_joinable;
static int s_kick_pending;
static char s_kick_dir[REPAIR_PATH_MAX];
static char s_exclude[REPAIR_PATH_MAX];

static uint64_t repair_mono_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ull + (uint64_t)ts.tv_nsec / 1000000ull;
}

static int path_is_mp4(const char *name)
{
    size_t n;

    if (!name)
        return 0;
    n = strlen(name);
    if (n < 4)
        return 0;
    return strcasecmp(name + n - 4, ".mp4") == 0;
}

static int path_ends_with(const char *name, const char *suf)
{
    size_t n;
    size_t s;

    if (!name || !suf)
        return 0;
    n = strlen(name);
    s = strlen(suf);
    if (n < s)
        return 0;
    return strcasecmp(name + n - s, suf) == 0;
}

static int path_excluded(const char *mp4_path, const char *exclude)
{
    if (!exclude || exclude[0] == '\0' || !mp4_path)
        return 0;
    return strcmp(mp4_path, exclude) == 0;
}

static int timed_out(uint64_t t0, int timeout_ms)
{
    return timeout_ms > 0 && (repair_mono_ms() - t0) >= (uint64_t)timeout_ms;
}

static void yield_sd(const char *exclude)
{
    useconds_t us = (exclude && exclude[0]) ? REPAIR_BUSY_SLEEP_US : REPAIR_IDLE_SLEEP_US;

    usleep(us);
}

/**
 * Remove orphan .idxbin / .auddat whose base .mp4 is missing or excluded.
 */
static void repair_clean_orphans(const char *dir, const char *exclude,
                                uint64_t t0, int timeout_ms,
                                media_record_repair_stats_t *st)
{
    DIR *dp;
    struct dirent *ent;
    char path[REPAIR_PATH_MAX];
    char base[REPAIR_PATH_MAX];

    dp = opendir(dir);
    if (!dp)
        return;

    while ((ent = readdir(dp)) != NULL) {
        size_t n;
        int is_idx;
        int is_aud;
        struct stat stf;

        if (timed_out(t0, timeout_ms)) {
            st->timed_out = 1;
            break;
        }
        if (ent->d_name[0] == '.')
            continue;

        is_idx = path_ends_with(ent->d_name, MP4_IDX_SUFFIX);
        is_aud = path_ends_with(ent->d_name, MP4_AUDDAT_SUFFIX);
        if (!is_idx && !is_aud)
            continue;

        if (snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name) >= (int)sizeof(path))
            continue;

        n = strlen(ent->d_name);
        if (is_idx)
            n -= strlen(MP4_IDX_SUFFIX);
        else
            n -= strlen(MP4_AUDDAT_SUFFIX);
        if (n >= sizeof(base) || n < 4)
            continue;
        memcpy(base, ent->d_name, n);
        base[n] = '\0';
        if (!path_is_mp4(base))
            continue;

        {
            char mp4_path[REPAIR_PATH_MAX];

            if (snprintf(mp4_path, sizeof(mp4_path), "%s/%s", dir, base) >=
                (int)sizeof(mp4_path))
                continue;
            if (path_excluded(mp4_path, exclude))
                continue;
            if (stat(mp4_path, &stf) == 0 && S_ISREG(stf.st_mode))
                continue; /* base exists; mp4 repair path owns sidecars */
        }

        if (unlink(path) == 0) {
            st->orphans++;
            log_info("record_repair: removed orphan %s", path);
        }
        yield_sd(exclude);
    }
    closedir(dp);
}

int media_record_repair_dir(const char *dir,
                            const char *exclude_mp4_path,
                            int timeout_ms,
                            media_record_repair_stats_t *out_stats)
{
    DIR *dp;
    struct dirent *ent;
    media_record_repair_stats_t st;
    uint64_t t0;
    char path[REPAIR_PATH_MAX];

    memset(&st, 0, sizeof(st));
    if (!dir || dir[0] == '\0')
        return -1;

    t0 = repair_mono_ms();
    log_info("record_repair: scan %s exclude=%s timeout=%dms", dir,
             exclude_mp4_path && exclude_mp4_path[0] ? exclude_mp4_path : "(none)",
             timeout_ms);

    repair_clean_orphans(dir, exclude_mp4_path, t0, timeout_ms, &st);

    dp = opendir(dir);
    if (!dp) {
        log_warn("record_repair: opendir failed %s", dir);
        if (out_stats)
            *out_stats = st;
        return -1;
    }

    while ((ent = readdir(dp)) != NULL) {
        struct stat stf;
        int r;

        if (timed_out(t0, timeout_ms)) {
            st.timed_out = 1;
            log_info("record_repair: timeout after %dms", timeout_ms);
            break;
        }
        if (ent->d_name[0] == '.')
            continue;
        if (!path_is_mp4(ent->d_name))
            continue;
        if (snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name) >= (int)sizeof(path))
            continue;
        if (path_excluded(path, exclude_mp4_path)) {
            st.skipped++;
            continue;
        }
        if (stat(path, &stf) != 0 || !S_ISREG(stf.st_mode))
            continue;

        st.scanned++;
        r = mp4_std_mux_repair_file(path);
        if (r == 0)
            st.repaired++;
        else if (r == 3) {
            st.repaired++;
            st.video_only++;
        } else if (r == 1)
            st.skipped++;
        else if (r == 2)
            st.removed++;
        else
            log_warn("record_repair: repair error %d on %s", r, path);

        yield_sd(exclude_mp4_path);
    }
    closedir(dp);

    log_info("record_repair: done scanned=%d repaired=%d video_only=%d "
             "removed=%d skipped=%d orphans=%d timed_out=%d",
             st.scanned, st.repaired, st.video_only, st.removed, st.skipped,
             st.orphans, st.timed_out);
    if (out_stats)
        *out_stats = st;
    return 0;
}

void media_record_repair_set_exclude(const char *mp4_path)
{
    pthread_mutex_lock(&s_lock);
    if (!mp4_path || mp4_path[0] == '\0')
        s_exclude[0] = '\0';
    else {
        strncpy(s_exclude, mp4_path, sizeof(s_exclude) - 1);
        s_exclude[sizeof(s_exclude) - 1] = '\0';
    }
    pthread_mutex_unlock(&s_lock);
}

static void *repair_thread(void *arg)
{
    char dir[REPAIR_PATH_MAX];
    char exclude[REPAIR_PATH_MAX];
    media_record_repair_stats_t st;
    int pending;

    (void)arg;

    do {
        pthread_mutex_lock(&s_lock);
        strncpy(dir, s_kick_dir, sizeof(dir) - 1);
        dir[sizeof(dir) - 1] = '\0';
        strncpy(exclude, s_exclude, sizeof(exclude) - 1);
        exclude[sizeof(exclude) - 1] = '\0';
        s_kick_pending = 0;
        pthread_mutex_unlock(&s_lock);

        (void)media_record_repair_dir(dir, exclude[0] ? exclude : NULL,
                                      REPAIR_DEFAULT_MS, &st);

        pthread_mutex_lock(&s_lock);
        pending = s_kick_pending;
        if (!pending)
            s_thread_running = 0;
        pthread_mutex_unlock(&s_lock);
    } while (pending);

    return NULL;
}

int media_record_repair_kick(const char *dir)
{
    int need_join = 0;

    if (!dir || dir[0] == '\0')
        return -1;

    pthread_mutex_lock(&s_lock);
    strncpy(s_kick_dir, dir, sizeof(s_kick_dir) - 1);
    s_kick_dir[sizeof(s_kick_dir) - 1] = '\0';

    if (s_thread_running) {
        s_kick_pending = 1;
        pthread_mutex_unlock(&s_lock);
        log_info("record_repair: kick queued (already running)");
        return 0;
    }
    if (s_thread_joinable) {
        need_join = 1;
        s_thread_joinable = 0;
    }
    pthread_mutex_unlock(&s_lock);

    if (need_join)
        (void)pthread_join(s_thread, NULL);

    pthread_mutex_lock(&s_lock);
    s_thread_running = 1;
    s_thread_joinable = 1;
    s_kick_pending = 0;
    if (pthread_create(&s_thread, NULL, repair_thread, NULL) != 0) {
        s_thread_running = 0;
        s_thread_joinable = 0;
        pthread_mutex_unlock(&s_lock);
        log_warn("record_repair: thread create failed");
        return -1;
    }
    pthread_mutex_unlock(&s_lock);
    log_info("record_repair: kicked for %s", dir);
    return 0;
}
