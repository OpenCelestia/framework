// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * NTP (Network Time Protocol) Implementation.
 * - Provides network time synchronization via NTP server.
 */

#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <errno.h>
#include <asm/types.h>
#include <sys/stat.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <time.h>
#include <netdb.h>
#include <sys/time.h>

#include "ntp.h"
#include "log.h"
#include "network.h"

#define LOG_TAG "ntp"

/* ============================================================================
 * Constants
 * ============================================================================ */

#define NTP_SERVER_PORT     123
#define NTP_RCV_TIMEOUT     3       /**< NTP receive timeout in seconds */
#define NTP_EPOCH_OFFSET    0x83aa7e80U  /**< Seconds from 1900 to 1970 */

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

/**
 * @brief NTP data packet structure.
 */
typedef struct {
    unsigned char  li_vn_mode;          /**< Leap indicator, version, mode */
    unsigned char  stratum;             /**< Stratum level */
    unsigned char  poll;                /**< Poll interval */
    unsigned char  precision;           /**< Clock precision */
    unsigned int   root_delay;          /**< Root delay */
    unsigned int   root_dispersion;     /**< Root dispersion */
    unsigned char  ref_id[4];           /**< Reference ID */
    unsigned int   ref_timestamp_high;  /**< Reference timestamp (seconds) */
    unsigned int   ref_timestamp_low;   /**< Reference timestamp (fraction) */
    unsigned int   ori_timestamp_high;  /**< Origin timestamp (seconds) */
    unsigned int   ori_timestamp_low;   /**< Origin timestamp (fraction) */
    unsigned int   recv_timestamp_high; /**< Receive timestamp (seconds) */
    unsigned int   recv_timestamp_low;  /**< Receive timestamp (fraction) */
    unsigned int   tran_timestamp_high; /**< Transmit timestamp (seconds) */
    unsigned int   tran_timestamp_low;  /**< Transmit timestamp (fraction) */
} ntp_packet_t;

/* ============================================================================
 * Module Static Variables
 * ============================================================================ */

static ntp_packet_t s_ntp_packet;
static long long    s_first_timestamp;
static long long    s_final_timestamp;
static long long    s_first_timestamp_us;
static long long    s_final_timestamp_us;

/* ============================================================================
 * Static Functions
 * ============================================================================ */

/**
 * @brief Process NTP response and calculate time difference.
 */
static int ntp_process_response(ntp_packet_t *new_pack, long long *diff, long long *delay,
                                long long *diff_us, long long *delay_us)
{
    struct timeval tv;
    long long temp_us;

    /* Get arrival timestamp T4 */
    gettimeofday(&tv, NULL);
    s_final_timestamp = NTP_EPOCH_OFFSET + tv.tv_sec;
    s_final_timestamp_us = tv.tv_usec;

    /* Convert network byte order to host byte order */
    new_pack->root_delay = ntohl(new_pack->root_delay);
    new_pack->root_dispersion = ntohl(new_pack->root_dispersion);
    new_pack->ref_timestamp_high = ntohl(new_pack->ref_timestamp_high);
    new_pack->ref_timestamp_low = ntohl(new_pack->ref_timestamp_low);
    new_pack->ori_timestamp_high = ntohl(new_pack->ori_timestamp_high);
    new_pack->ori_timestamp_low = ntohl(new_pack->ori_timestamp_low);
    new_pack->recv_timestamp_high = ntohl(new_pack->recv_timestamp_high);
    new_pack->recv_timestamp_low = ntohl(new_pack->recv_timestamp_low);
    new_pack->tran_timestamp_high = ntohl(new_pack->tran_timestamp_high);
    new_pack->tran_timestamp_low = ntohl(new_pack->tran_timestamp_low);

    /* Calculate time difference: ((T2-T1)+(T3-T4))/2 */
    *diff = ((new_pack->recv_timestamp_high - s_first_timestamp) +
             (new_pack->tran_timestamp_high - s_final_timestamp)) >> 1;
    temp_us = (((long long)new_pack->recv_timestamp_low +
                new_pack->tran_timestamp_low) * 1000000) >> 32;
    *diff_us = (temp_us - (s_first_timestamp_us + s_final_timestamp_us)) >> 1;

    /* Calculate delay */
    *delay = ((new_pack->recv_timestamp_high - s_first_timestamp) -
              (new_pack->tran_timestamp_high - s_final_timestamp)) >> 1;
    temp_us = (((long long)new_pack->recv_timestamp_low -
                new_pack->tran_timestamp_low) * 1000000) >> 32;
    *delay_us = (temp_us - s_first_timestamp_us + s_final_timestamp_us) >> 1;

    return 0;
}

/**
 * @brief Initialize NTP packet parameters.
 */
static int ntp_init_packet(void)
{
    struct timeval tv;

    memset(&s_ntp_packet, 0, sizeof(s_ntp_packet));
    s_ntp_packet.li_vn_mode = (3 << 6) | (3 << 3) | (3);

    /* Get initial timestamp T1 */
    gettimeofday(&tv, NULL);
    s_first_timestamp = NTP_EPOCH_OFFSET + tv.tv_sec;
    s_first_timestamp_us = tv.tv_usec;
    s_ntp_packet.ori_timestamp_high = htonl(s_first_timestamp);
    s_ntp_packet.ori_timestamp_low = htonl(s_first_timestamp_us);

    return 0;
}

/* ============================================================================
 * Public Functions
 * ============================================================================ */

int ntp_init(void)
{
    return NETWORK_OK;
}

int ntp_deinit(void)
{
    return NETWORK_OK;
}

static int ntp_resolve_server(const char *host, struct in_addr *out)
{
    struct addrinfo hints;
    struct addrinfo *result = NULL;
    struct addrinfo *p;

    if (!host || !out) {
        return -1;
    }

    if (inet_pton(AF_INET, host, out) == 1) {
        return 0;
    }

    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    if (getaddrinfo(host, NULL, &hints, &result) != 0 || !result) {
        log_error("NTP resolve failed: server=%s", host);
        return -1;
    }

    for (p = result; p != NULL; p = p->ai_next) {
        if (p->ai_family == AF_INET) {
            struct sockaddr_in *addr = (struct sockaddr_in *)p->ai_addr;
            *out = addr->sin_addr;
            freeaddrinfo(result);
            return 0;
        }
    }

    freeaddrinfo(result);
    log_error("NTP resolve failed: no IPv4 for server=%s", host);
    return -1;
}

int ntp_set(char *ntp_server_ip)
{
    int ret;
    int sock_fd = -1;
    int recv_len;
    fd_set fds_read;
    ntp_packet_t new_pack = {0};
    long long diff_time = 0;
    long long delay_time = 0;
    long long diff_time_sec = 0;
    long long delay_time_sec = 0;
    long long diff_time_us = 0;
    long long delay_time_us = 0;
    long long time_us = 0;
    struct timeval timeout;
    struct timeval tv;
    struct sockaddr_in server_addr;
    struct sockaddr_in client_addr;
    struct in_addr server_in;

    if (!ntp_server_ip || ntp_server_ip[0] == '\0') {
        return NETWORK_ERROR_INVALID_PARAM;
    }

    if (ntp_resolve_server(ntp_server_ip, &server_in) != 0) {
        return NETWORK_ERROR_OPERATION_FAILED;
    }

    sock_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock_fd < 0) {
        log_error("NTP socket create failed");
        return NETWORK_ERROR_OPERATION_FAILED;
    }

    server_addr.sin_addr = server_in;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(NTP_SERVER_PORT);

    ntp_init_packet();

    /* Send NTP request packet (send twice for reliability) */
    sendto(sock_fd, &s_ntp_packet, sizeof(s_ntp_packet), 0,
           (struct sockaddr *)&server_addr, sizeof(struct sockaddr));
    sendto(sock_fd, &s_ntp_packet, sizeof(s_ntp_packet), 0,
           (struct sockaddr *)&server_addr, sizeof(struct sockaddr));

    timeout.tv_sec = NTP_RCV_TIMEOUT;
    timeout.tv_usec = 0;
    FD_ZERO(&fds_read);
    FD_SET(sock_fd, &fds_read);

    ret = select(sock_fd + 1, &fds_read, NULL, NULL, &timeout);
    if (ret <= 0) {
        log_warn("NTP request %s: server=%s",
                 (ret == 0) ? "timeout" : "failed", ntp_server_ip);
        close(sock_fd);
        return (ret == 0) ? NETWORK_ERROR_TIMEOUT : NETWORK_ERROR_OPERATION_FAILED;
    }

    if (FD_ISSET(sock_fd, &fds_read)) {
        bzero((char *)&client_addr, sizeof(struct sockaddr_in));
        recv_len = recv(sock_fd, &new_pack, sizeof(new_pack), 0);
        if (recv_len == (int)sizeof(new_pack)) {
            ntp_process_response(&new_pack, &diff_time, &delay_time,
                                 &diff_time_us, &delay_time_us);
        } else {
            log_error("NTP response size mismatch: got=%d, expected=%zu",
                      recv_len, sizeof(new_pack));
        }
    }

    close(sock_fd);

    diff_time_sec = diff_time;
    delay_time_sec = delay_time;

    /* Calculate actual timestamp */
    gettimeofday(&tv, NULL);
    tv.tv_sec = tv.tv_sec + diff_time_sec + delay_time_sec;
    time_us = tv.tv_usec + diff_time_us + delay_time_us;

    if (time_us < 0) {
        tv.tv_sec -= 1;
        tv.tv_usec = time_us + 1000000;
    } else {
        tv.tv_sec += time_us / 1000000;
        tv.tv_usec = time_us % 1000000;
    }

    if (settimeofday(&tv, NULL) != 0) {
        log_error("settimeofday failed");
        return NETWORK_ERROR_OPERATION_FAILED;
    }

    log_info("NTP sync success: server=%s, time=%ld.%03ld",
             ntp_server_ip, tv.tv_sec, tv.tv_usec / 1000);

    return NETWORK_OK;
}
