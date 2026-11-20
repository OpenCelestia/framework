// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/services/network.
 *
 * Ping Implementation.
 * - Provides ICMP ping functionality for IPv4 and IPv6.
 */

#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <netinet/ip_icmp.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <netinet/icmp6.h>
#include <stdio.h>
#include <sys/types.h>

#include "ping.h"
#include "network.h"
#include "system_types.h"
#include "system_core.h"
#include "log.h"

#define LOG_TAG "ping"

#define PING_IPV6_SEND_DATA "-------abcdefghigk------"

/**
 * @brief Ping IP type enumeration.
 */
typedef enum {
    PING_IP_TYPE_IPV4 = 0,
    PING_IP_TYPE_IPV6 = 1
} ping_ip_type_t;

/**
 * @brief Calculate ICMP checksum.
 * @param addr  Address of data to checksum.
 * @param len   Length of data.
 * @return Calculated checksum.
 */
static unsigned short cal_chksum(unsigned short *addr, int len)
{
    int nleft = len;
    int sum = 0;
    unsigned short *w = addr;
    unsigned short answer = 0;

    while (nleft > 1) {
        sum += *w++;
        nleft -= 2;
    }
    if (nleft == 1) {
        *(unsigned char *)(&answer) = *(unsigned char *)w;
        sum += answer;
    }
    sum = (sum >> 16) + (sum & 0xffff);
    sum += (sum >> 16);
    answer = ~sum;
    return answer;
}

/**
 * @brief Check if socket is readable or writable with timeout.
 * @param handle    Socket handle.
 * @param readable  Check for readable.
 * @param writable  Check for writable.
 * @param wait_us   Wait timeout in microseconds.
 * @return 1 if ready, 0 if timeout, negative on error.
 */
static int ping_select_socket_read_write(int handle, int readable, int writable, int wait_us)
{
    struct timeval timeo;
    fd_set rfds, wfds, efds;
    int res = 0;
    int can = 0;

    SYSTEM_EXPECT_RETURN_VAL(handle >= 0, 0);

    if (wait_us >= 0) {
        timeo.tv_sec = wait_us / 1000000;
        timeo.tv_usec = wait_us % 1000000;
    }
    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    FD_ZERO(&efds);

    if (readable) {
        FD_SET(handle, &rfds);
    }

    if (writable) {
        FD_SET(handle, &wfds);
    }

    FD_SET(handle, &efds);

    res = select(handle + 1, &rfds, &wfds, &efds, wait_us >= 0 ? &timeo : NULL);

    if (res < 0) {
        return NETWORK_ERROR_TIMEOUT;
    } else if (res == 0) {
        return 0;
    }

    SYSTEM_EXPECT_RETURN_VAL(!FD_ISSET(handle, &efds), 0);

    if (readable) {
        can |= FD_ISSET(handle, &rfds) ? 1 : 0;
    }

    if (writable) {
        can |= FD_ISSET(handle, &wfds) ? 1 : 0;
    }

    return can;
}

/**
 * @brief Send buffer to IPv4 address.
 */
static int ping_sock_send_buffer_to(int handle, unsigned char *buffer, int len,
                                    char *to_ip, unsigned short to_port)
{
    struct sockaddr_in addr_in;
    int addr_len = sizeof(addr_in);
    int sendret = 0;

    SYSTEM_EXPECT_RETURN_VAL(handle >= 0, -1);
    SYSTEM_EXPECT_RETURN_VAL(NULL != buffer, -1);
    SYSTEM_EXPECT_RETURN_VAL(len > 0, -1);

    memset(&addr_in, 0, sizeof(addr_in));
    addr_in.sin_family = AF_INET;
    addr_in.sin_port = htons(to_port);
    SYSTEM_EXPECT_RETURN_VAL(inet_pton(AF_INET, to_ip, (&addr_in.sin_addr)), -1);

    sendret = sendto(handle, buffer, len, 0, (struct sockaddr *)(&addr_in), addr_len);
    return sendret;
}

/**
 * @brief Send buffer to IPv6 address.
 */
static int ping_sock_send_buffer_to_ipv6(int handle, unsigned char *buffer, int len,
                                         char *to_ip, unsigned short to_port)
{
    struct sockaddr_in6 addr_in;
    int addr_len = sizeof(addr_in);
    int sendret = 0;

    SYSTEM_EXPECT_RETURN_VAL(handle >= 0, -1);
    SYSTEM_EXPECT_RETURN_VAL(NULL != buffer, -1);
    SYSTEM_EXPECT_RETURN_VAL(len > 0, -1);

    memset(&addr_in, 0, sizeof(addr_in));
    addr_in.sin6_family = AF_INET6;
    addr_in.sin6_port = htons(to_port);
    SYSTEM_EXPECT_RETURN_VAL(inet_pton(AF_INET6, to_ip, (&addr_in.sin6_addr)), -1);

    sendret = sendto(handle, buffer, len, 0, (const struct sockaddr *)(&addr_in), addr_len);
    return sendret;
}

/**
 * @brief Receive buffer from IPv4 address.
 */
static int ping_socket_recv_buffer_from(int handle, unsigned char *buffer, int len,
                                        char *from_ip, unsigned short *from_port)
{
    struct sockaddr_in addr_in;
    socklen_t addr_len = sizeof(addr_in);
    int recvn = 0;

    SYSTEM_EXPECT_RETURN_VAL(handle >= 0, -1);
    SYSTEM_EXPECT_RETURN_VAL(NULL != buffer, -1);
    SYSTEM_EXPECT_RETURN_VAL(len > 0, -1);

    recvn = recvfrom(handle, buffer, len, 0, (struct sockaddr *)(&addr_in), &addr_len);

    if (recvn < 0) {
        if (EAGAIN == errno || EINTR == errno) {
            return 0;
        }
    }

    SYSTEM_EXPECT_RETURN_VAL(!(recvn < 0), -1);

    if (NULL != from_ip) {
        inet_ntop(AF_INET, (&addr_in.sin_addr), from_ip, INET_ADDRSTRLEN);
    }

    if (NULL != from_port) {
        *from_port = ntohs(addr_in.sin_port);
    }

    return recvn;
}

/**
 * @brief Receive buffer from IPv6 address.
 */
static int ping_socket_recv_buffer_from_ipv6(int handle, unsigned char *buffer, int len,
                                             char *from_ip, unsigned short *from_port)
{
    struct sockaddr_in6 addr_in;
    socklen_t addr_len = sizeof(addr_in);
    int recvn = 0;

    SYSTEM_EXPECT_RETURN_VAL(handle >= 0, -1);
    SYSTEM_EXPECT_RETURN_VAL(NULL != buffer, -1);
    SYSTEM_EXPECT_RETURN_VAL(len > 0, -1);

    memset(&addr_in, 0, sizeof(addr_in));
    addr_in.sin6_family = AF_INET6;

    recvn = recvfrom(handle, buffer, len, 0, (struct sockaddr *)(&addr_in), &addr_len);

    if (recvn < 0) {
        if (EAGAIN == errno || EINTR == errno) {
            return 0;
        }
    }

    SYSTEM_EXPECT_RETURN_VAL(!(recvn < 0), -1);

    if (NULL != from_ip) {
        inet_ntop(AF_INET6, (&addr_in.sin6_addr), from_ip, INET6_ADDRSTRLEN);
    }

    if (NULL != from_port) {
        *from_port = ntohs(addr_in.sin6_port);
    }

    return recvn;
}

int ping_ipv6(char *dest, int ttl, int sequence, int timeout)
{
    int recvn = 0;
    long long sendts = 0, recvts = 0;
    int pingms = -1;
    int nbyte = 0;
    unsigned char bytes[128];
    struct icmp6_hdr *pack = NULL;
    int reuse = 1;
    int sock = -1;
    int ret = 0;

    /* Build data packet (8 bytes header + data) */
    memcpy(bytes + 8, PING_IPV6_SEND_DATA, sizeof(PING_IPV6_SEND_DATA));

    /* Create raw socket */
    sock = socket(AF_INET6, SOCK_RAW, IPPROTO_ICMPV6);
    SYSTEM_EXPECT_RETURN_VAL(sock >= 0, NETWORK_ERROR_OPERATION_FAILED);

    /* Set socket address reuse */
    ret = setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (void *)(&reuse), sizeof(reuse));
    if (ret) {
        log_warn("setsockopt SO_REUSEADDR failed: %d", ret);
    }

    if (!ttl) {
        ttl = 64;
    }

    if (!timeout) {
        timeout = 1000 * 1000;
    }

    setsockopt(sock, IPPROTO_IP, IP_TTL, (void *)(&ttl), sizeof(ttl));

    /* Record send time */
    sendts = system_get_sys_run_time64();

    /* Build request packet */
    nbyte = sizeof(struct icmp6_hdr) + sizeof(PING_IPV6_SEND_DATA);

    if (nbyte > (int)sizeof(bytes)) {
        goto return_icmp_pingpong;
    }

    pack = (struct icmp6_hdr *)(bytes);
    pack->icmp6_type = ICMP6_ECHO_REQUEST;
    pack->icmp6_code = 0;
    pack->icmp6_cksum = 0;
    pack->icmp6_cksum = cal_chksum((unsigned short *)pack, nbyte);

    /* Send packet */
    ret = ping_sock_send_buffer_to_ipv6(sock, bytes, nbyte, dest, 0);
    if (ret != nbyte) {
        goto return2_icmp_pingpong;
    }

    /* Wait for reply */
    if (!timeout) {
        timeout = 1000 * 1000;  /* Default 1 second */
    }

    while (ping_select_socket_read_write(sock, 1, 0, timeout)) {
        /* Receive packet */
        recvts = system_get_sys_run_time64();
        recvn = ping_socket_recv_buffer_from_ipv6(sock, bytes, sizeof(bytes), NULL, NULL);

        /* Check receive length */
        if (recvn >= (int)(sizeof(struct ip) + sizeof(struct icmp6_hdr) + sizeof(PING_IPV6_SEND_DATA))) {
            log_warn("recv len error");
            break;
        }

        /* Parse received packet */
        pack = (struct icmp6_hdr *)(bytes);
        if (ICMP6_ECHO_REPLY == pack->icmp6_type && recvn == nbyte) {
            /* Calculate round-trip time */
            pingms = recvts - sendts;
            break;
        }
    }

return2_icmp_pingpong:
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }

return_icmp_pingpong:
    /* Return: ping time (ms, >=0) on success, network_error_t (<0) on failure */
    if (pingms < 0) {
        return NETWORK_ERROR_TIMEOUT;
    }
    return pingms;
}

int ping_ipv4(char *dest, int ttl, int sequence, int timeout)
{
    int recvn = 0;
    long long sendts = 0, recvts = 0;
    int pingts = -1;
    int nbyte = 0;
    unsigned char bytes[128];
    struct icmp *pack = NULL;
    struct ip *ip_hdr = NULL;
    int reuse = 1;
    int sock = -1;

    /* Create raw socket */
    sock = socket(AF_INET, SOCK_RAW, IPPROTO_ICMP);
    SYSTEM_EXPECT_RETURN_VAL(sock >= 0, NETWORK_ERROR_OPERATION_FAILED);

    /* Set socket address reuse */
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (void *)(&reuse), sizeof(reuse));

    if (!ttl) {
        ttl = 64;
    }

    setsockopt(sock, IPPROTO_IP, IP_TTL, (void *)(&ttl), sizeof(ttl));

    /* Record send time */
    sendts = system_get_sys_run_time64();

    /* Build request packet */
    nbyte = sizeof(pack[0]);
    SYSTEM_EXPECT_VERBOSE_JUMP(nbyte <= (int)sizeof(bytes), return_icmp_pingpong);

    pack = (struct icmp *)(bytes);
    pack->icmp_type = ICMP_ECHO;
    pack->icmp_code = 0;
    pack->icmp_cksum = 0;
    pack->icmp_seq = sequence;
    pack->icmp_id = (unsigned short)(sendts);
    pack->icmp_cksum = cal_chksum((unsigned short *)pack, nbyte);

    /* Send packet */
    SYSTEM_EXPECT_VERBOSE_JUMP(ping_sock_send_buffer_to(sock, bytes, nbyte, dest, 0) == nbyte,
                               return2_icmp_pingpong);

    /* Wait for reply */
    if (!timeout) {
        timeout = 1000 * 1000;  /* Default 1 second */
    }

    while (ping_select_socket_read_write(sock, 1, 0, timeout)) {
        /* Receive packet */
        recvts = system_get_sys_run_time64();
        recvn = ping_socket_recv_buffer_from(sock, bytes, sizeof(bytes), NULL, NULL);

        /* Check receive length */
        SYSTEM_EXPECT_VERBOSE_BREAK(recvn >= (int)(sizeof(ip_hdr[0]) + sizeof(pack[0])));

        /* Parse received packet */
        ip_hdr = (struct ip *)(bytes);
        pack = (struct icmp *)(ip_hdr + 1);

        /* Validate packet */
        if (ICMP_ECHOREPLY == pack->icmp_type &&
            (unsigned short)(sendts) == pack->icmp_id &&
            sequence == pack->icmp_seq) {
            /* Calculate round-trip time */
            pingts = recvts - sendts;
            break;
        }
    }

return2_icmp_pingpong:
    if (sock >= 0) {
        close(sock);
        sock = -1;
    }

return_icmp_pingpong:
    /* Return: ping time (ms, >=0) on success, network_error_t (<0) on failure */
    if (pingts < 0) {
        return NETWORK_ERROR_TIMEOUT;
    }
    return pingts;
}
