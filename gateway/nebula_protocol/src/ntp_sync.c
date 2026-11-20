#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <sys/time.h>
#include <errno.h>
#include <netdb.h>
#include <net/if.h>
#include <ifaddrs.h>
#include <pthread.h>
#include "ntp_sync.h"
#include "wifi_event.h"

// NTP协议相关定义
#define NTP_PACKET_SIZE 48
#define NTP_PORT 123
#define NTP_TIMESTAMP_DELTA 2208988800UL  // 从1900年到1970年的秒数差

#define DEFAULT_NTP_SERVER      "pool.ntp.org"
/* Last entry is numeric on purpose: / is read-only squashfs on some boards, so
 * /etc/resolv.conf may be missing and every name lookup returns EAI_AGAIN. */
static const char *const s_ntp_fallback_servers[] = {
    "ntp.aliyun.com",
    "203.107.6.88",
};
#define NTP_SYN_PIEROD          (3600)
#define NTP_WIFI_PROBE_SEC      60
#define NTP_RETRY_INTERVAL_SEC  5
#define NTP_PROBE_POLL_SEC      2

static time_t last_sync_time = 0;
static int ntp_success = 0;
static bool net_connected = false;

static pthread_mutex_t s_ntp_mtx = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_ntp_cond = PTHREAD_COND_INITIALIZER;
static int s_ntp_sync_pending = 0;
static int s_ntp_event_registered = 0;

// NTP数据包结构
typedef struct {
    uint8_t li_vn_mode;      //  leap indicator, version, mode
    uint8_t stratum;         // 时钟层级
    uint8_t poll;            // 轮询间隔
    uint8_t precision;       // 精度
    uint32_t root_delay;     // 根延迟
    uint32_t root_dispersion;// 根离散
    uint32_t ref_id;         // 参考ID
    uint32_t ref_tm_s;       // 参考时间(秒)
    uint32_t ref_tm_f;       // 参考时间(毫秒)
    uint32_t orig_tm_s;      // 原始时间(秒)
    uint32_t orig_tm_f;      // 原始时间(毫秒)
    uint32_t rx_tm_s;        // 接收时间(秒)
    uint32_t rx_tm_f;        // 接收时间(毫秒)
    uint32_t tx_tm_s;        // 发送时间(秒)
    uint32_t tx_tm_f;        // 发送时间(毫秒)
} ntp_packet;

/**
 * 解析域名获取IP地址
 * 
 * @param hostname 域名或主机名
 * @param ip_addr 存储解析得到的IP地址
 * @return 0表示成功，非0表示失败
 */
int resolve_hostname(const char* hostname, char* ip_addr, size_t ip_addr_len) {
    struct addrinfo hints, *result, *p;
    int status;
    
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;  // 支持IPv4和IPv6
    hints.ai_socktype = SOCK_DGRAM;
    
    if ((status = getaddrinfo(hostname, NULL, &hints, &result)) != 0) {
        fprintf(stderr, "getaddrinfo fail: %s\n", gai_strerror(status));
        return -1;
    }
    
    // 尝试获取第一个可用的IPv4地址
    for (p = result; p != NULL; p = p->ai_next) {
        void* addr;
        if (p->ai_family == AF_INET) {  // IPv4
            struct sockaddr_in* ipv4 = (struct sockaddr_in*)p->ai_addr;
            addr = &(ipv4->sin_addr);
            inet_ntop(p->ai_family, addr, ip_addr, ip_addr_len);
            freeaddrinfo(result);
            return 0;
        }
    }
    
    freeaddrinfo(result);
    return -2;
}

bool network_connected()
{
    return net_connected;
}

void set_network_connected(bool sta)
{
    net_connected = sta;
}

/**
 * 从NTP服务器获取当前时间
 * 
 * @param server NTP服务器地址或主机名
 * @param timestamp 用于存储获取到的时间戳(秒)
 * @return 0表示成功，非0表示失败
 */
int get_ntp_time(const char* server, time_t* timestamp) {
    int sockfd;
    struct sockaddr_in serv_addr;
    ntp_packet packet;
    struct timeval timeout;
    char ip_addr[INET_ADDRSTRLEN];  // 存储解析后的IP地址
    
    // 解析服务器地址（支持域名）
    if (resolve_hostname(server, ip_addr, sizeof(ip_addr)) != 0) {
        net_connected = false;
        fprintf(stderr, "can not resolve server address: %s\n", server);
        return -3;
    }
    //printf("resolve server ip: %s\n", ip_addr);
    
    // 创建UDP套接字
    if ((sockfd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP)) < 0) {
        net_connected = false;
        fprintf(stderr, "create socket fail: %s\n", strerror(errno));
        return -4;
    }
    
    // 设置超时(5秒)
    timeout.tv_sec = 5;
    timeout.tv_usec = 0;
    if (setsockopt(sockfd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) < 0) {
        net_connected = false;
        fprintf(stderr, "setsockopt fail: %s\n", strerror(errno));
        close(sockfd);
        return -5;
    }
    
    // 初始化服务器地址结构
    memset(&serv_addr, 0, sizeof(serv_addr));
    serv_addr.sin_family = AF_INET;
    serv_addr.sin_port = htons(NTP_PORT);
    
    // 转换IP地址
    if (inet_pton(AF_INET, ip_addr, &serv_addr.sin_addr) <= 0) {
        net_connected = false;
        fprintf(stderr, "invalid IP address: %s\n", ip_addr);
        close(sockfd);
        return -6;
    }
    
    // 初始化NTP数据包
    memset(&packet, 0, NTP_PACKET_SIZE);
    packet.li_vn_mode = 0x1b;  // LI=0, VN=4, Mode=3 (客户端模式)
    
    // 发送NTP请求
    if (sendto(sockfd, &packet, NTP_PACKET_SIZE, 0, 
               (struct sockaddr*)&serv_addr, sizeof(serv_addr)) < 0) {
        fprintf(stderr, "sendto fail: %s\n", strerror(errno));
        close(sockfd);
        return -7;
    }
    
    // 接收NTP响应
    socklen_t len = sizeof(serv_addr);
    ssize_t bytes_received = recvfrom(sockfd, &packet, NTP_PACKET_SIZE, 0,
                                     (struct sockaddr*)&serv_addr, &len);
    if (bytes_received < 0) {
        fprintf(stderr, "recvfrom fail: %s\n", strerror(errno));
        close(sockfd);
        return -8;
    }
    
    close(sockfd);
    
    // 转换NTP时间到Unix时间戳
    *timestamp = ntohl(packet.tx_tm_s) - NTP_TIMESTAMP_DELTA;
    net_connected = true;
    
    return 0;
}

/**
 * 同步系统时间到NTP服务器时间
 * 
 * @param server NTP服务器地址
 * @return 0表示成功，非0表示失败
 */
int sync_ntp(char* server) {
    time_t ntp_time;
    struct timeval tv;
    int ret;
    size_t i;
    
    if (gettimeofday(&tv, NULL) < 0) {
        fprintf(stderr, "get system time fail: %s\n", strerror(errno));
        return -9;
    }
    if (ntp_success && (tv.tv_sec <= last_sync_time || tv.tv_sec - last_sync_time < NTP_SYN_PIEROD))
    {
        return -10;
    }
    if (NULL != server)
    {
        ret = get_ntp_time(server, &ntp_time);
    }
    else
    {
        ret = get_ntp_time(DEFAULT_NTP_SERVER, &ntp_time);
        for (i = 0; ret != 0 && i < sizeof(s_ntp_fallback_servers) / sizeof(s_ntp_fallback_servers[0]); i++) {
            fprintf(stderr, "ntp: retry with %s\n", s_ntp_fallback_servers[i]);
            ret = get_ntp_time(s_ntp_fallback_servers[i], &ntp_time);
        }
    }
    if (ret != 0) {
        fprintf(stderr, "get ntp time fail, ret: %d\n", ret);
        return ret;
    }
    
    // 设置系统时间
    tv.tv_sec = ntp_time;
    tv.tv_usec = 0;
    
    if (settimeofday(&tv, NULL) < 0) {
        fprintf(stderr, "set system time fail: %s\n", strerror(errno));
        return -11;
    }
    
    last_sync_time = ntp_time;
    ntp_success = 1;
    printf("sync system time to: %s", ctime(&ntp_time));
    return 0;
}

static bool ntp_wifi_iface_exists(void)
{
    return if_nametoindex("wlan0") != 0;
}

static long long ntp_monotonic_sec(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec;
}

static void ntp_request_sync(void)
{
    pthread_mutex_lock(&s_ntp_mtx);
    s_ntp_sync_pending = 1;
    pthread_cond_signal(&s_ntp_cond);
    pthread_mutex_unlock(&s_ntp_mtx);
}

static bool ntp_iface_has_valid_ip(const char *iface)
{
    struct ifaddrs *ifaddr = NULL;
    struct ifaddrs *ifa = NULL;
    bool ok = false;

    if (!iface || getifaddrs(&ifaddr) != 0)
        return false;

    for (ifa = ifaddr; ifa != NULL; ifa = ifa->ifa_next) {
        struct sockaddr_in *sin;

        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET)
            continue;
        if (strcmp(ifa->ifa_name, iface) != 0)
            continue;
        sin = (struct sockaddr_in *)ifa->ifa_addr;
        if (sin->sin_addr.s_addr != 0 && sin->sin_addr.s_addr != htonl(INADDR_LOOPBACK)) {
            ok = true;
            break;
        }
    }

    freeifaddrs(ifaddr);
    return ok;
}

static void ntp_wifi_event_handler(const wifi_event_t *event)
{
    if (!event)
        return;

    if (event->type == WIFI_EVENT_NETWORK_CONNECTED
            || event->type == WIFI_EVENT_CONNECTION_CHANGED) {
        ntp_request_sync();
    }
}

static void ntp_register_wifi_events(void)
{
    if (s_ntp_event_registered)
        return;

    (void)wifi_event_init();
    if (wifi_event_register_handler(WIFI_EVENT_NETWORK_CONNECTED, ntp_wifi_event_handler) == 0
            && wifi_event_register_handler(WIFI_EVENT_CONNECTION_CHANGED, ntp_wifi_event_handler) == 0) {
        s_ntp_event_registered = 1;
    }
}

static void ntp_unregister_wifi_events(void)
{
    if (!s_ntp_event_registered)
        return;

    (void)wifi_event_unregister_handler(WIFI_EVENT_NETWORK_CONNECTED, ntp_wifi_event_handler);
    (void)wifi_event_unregister_handler(WIFI_EVENT_CONNECTION_CHANGED, ntp_wifi_event_handler);
    s_ntp_event_registered = 0;
}

static int ntp_cond_timedwait_sec(int sec)
{
    struct timespec ts;

    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += sec;
    return pthread_cond_timedwait(&s_ntp_cond, &s_ntp_mtx, &ts);
}

void *ntp_background_sync_thread(void *arg)
{
    long long probe_start = ntp_monotonic_sec();
    int wifi_seen = 0;
    int had_ip = 0;

    (void)arg;

    ntp_register_wifi_events();
    ntp_request_sync();

    for (;;) {
        long long elapsed = ntp_monotonic_sec() - probe_start;
        int has_ip = ntp_iface_has_valid_ip("wlan0");
        int do_sync = 0;
        int wait_sec = NTP_SYN_PIEROD;

        if (ntp_wifi_iface_exists())
            wifi_seen = 1;

        if (!wifi_seen && elapsed >= NTP_WIFI_PROBE_SEC) {
            printf("ntp: no wlan0 within %ds, stop background sync\n", NTP_WIFI_PROBE_SEC);
            break;
        }

        if (has_ip && !had_ip)
            ntp_request_sync();
        had_ip = has_ip;

        if (elapsed < NTP_WIFI_PROBE_SEC)
            wait_sec = NTP_PROBE_POLL_SEC;

        pthread_mutex_lock(&s_ntp_mtx);
        if (!s_ntp_sync_pending)
            (void)ntp_cond_timedwait_sec(wait_sec);
        do_sync = s_ntp_sync_pending;
        s_ntp_sync_pending = 0;
        pthread_mutex_unlock(&s_ntp_mtx);

        if (!do_sync)
            continue;

        if (!wifi_seen && elapsed >= NTP_WIFI_PROBE_SEC)
            continue;

        {
            int ret = sync_ntp(NULL);

            if (ret == 0) {
                continue;
            }
            if (ret == -10) {
                continue;
            }
            sleep(NTP_RETRY_INTERVAL_SEC);
            ntp_request_sync();
        }
    }

    ntp_unregister_wifi_events();
    return NULL;
}

#if 0
// 示例用法
int main(int argc, char* argv[]) {
    const char* ntp_server = "pool.ntp.org";
    
    // 如果提供了命令行参数，则使用指定的NTP服务器
    if (argc > 1) {
        ntp_server = argv[1];
    }
    
    // 检查是否以root权限运行(设置系统时间需要root权限)
    if (getuid() != 0) {
        fprintf(stderr, "错误: 同步系统时间需要root权限，请使用sudo运行\n");
        return 1;
    }
    
    int result = sync_ntp(ntp_server);
    return result != 0 ? 1 : 0;
}
#endif