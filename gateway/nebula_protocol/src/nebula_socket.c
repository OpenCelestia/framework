#include "stdio.h"
#include "stdlib.h"
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/select.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/stat.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/un.h>
#include <errno.h>
#include <pthread.h>

#include "nebula_protocol.h"
#include "nebula_net_protocol.h"
#include "nebula_common.h"
#include "nebula_socket.h"
#include "system_thread.h"
#include "gthread.h"
#include "http_server.h"
#include "log.h"

#define LOG_TAG "NEBULA_NETWORK_SOCKET"

/* Send 2KB data at once */
#define NET_PACKET_SEND_BUF_LEN			(2 * 1024)
#define MAX_NET_CLIENT_NUM              12

#define NET_PACKET_RECV_BUF_LEN         (1024 * 1024)

#define LOCAL_SOCKET_PATH "/tmp/unix_socket"

THREAD_RUN_DEF(net_protocol);

typedef struct
{
	int 			iRun;
	unsigned int 	unPort;
	int 			iListenFd;

	int 			iLisFdLocal;
	net_client_t    net_client[MAX_NET_CLIENT_NUM];

	GMutex gMutexMgr;
} net_info_mgr;


net_info_mgr	*g_pProtocolInfo = NULL;
static int s_nebula_server_inited = 0;
static void net_protocol_wake_blocking_io(net_info_mgr *pMgr);
static int net_take_fd_locked(int *fd_slot);

/* Forward declaration (used in net_listen_delete cleanup). */
int net_deinit_client(net_client_t * client);

int net_send_data(net_client_t *client,int sock,char *pData,int iDataSize)
{
    g_mutex_lock(&client->mutex);
	int remain = iDataSize, sent = 0 ,offset = 0;
	while(remain)
	{
        int iPackLen = remain < 1024 ? remain : 1024;
		sent = send(sock, pData + offset, iPackLen, 0);

		if (sent < 0)
		{
			log_error("Send failed: errno=%d (%s)", errno, strerror(errno));
			g_mutex_unlock(&client->mutex);
			return(-1);
		}
		offset = offset + sent;
		remain = remain - sent;
	}
    g_mutex_unlock(&client->mutex);
	return 0;
}

/* AliOS/lwIP reports "Connection already in progress" as errno 119 when send()
 * cannot queue (snd buffer full or another send on this pcb). Not a dead peer. */
static int net_send_errno_retryable(int e)
{
#ifndef EWOULDBLOCK
#define EWOULDBLOCK EAGAIN
#endif
	if (e == EAGAIN || e == EWOULDBLOCK || e == EINPROGRESS || e == EALREADY || e == 119)
		return 1;
	return 0;
}

static int net_send_errno_fatal(int e)
{
	return e == EPIPE || e == ECONNRESET || e == ENOTCONN || e == EBADF || e == ECONNABORTED;
}

int net_send_data_no_lock(int sock, char *pData, int iDataSize)
{
	int remain = iDataSize, sent = 0 ,offset = 0;
	int retries = 0;
	while(remain)
	{
        int iPackLen = remain < 1024 ? remain : 1024;
		/* Avoid SIGPIPE when peer (PC) is gone. */
#ifdef MSG_NOSIGNAL
		sent = send(sock, pData + offset, iPackLen, MSG_NOSIGNAL);
#else
		sent = send(sock, pData + offset, iPackLen, 0);
#endif
		if (sent < 0)
		{
			static int s_last_errno = 0;
			static long long s_last_log_ms = 0;
			long long now_ms = system_get_sys_run_time64();
			int e = errno;

			if (net_send_errno_retryable(e) && retries < 40) {
				retries++;
				usleep(5 * 1000);
				continue;
			}
			if (s_last_errno != e || now_ms - s_last_log_ms > 1000) {
				if (net_send_errno_fatal(e))
					log_warn("Send failed (no lock): errno=%d (%s) sock=%d (peer closed?)",
					         e, strerror(e), sock);
				else
					log_warn("Send failed (no lock): errno=%d (%s) sock=%d",
					         e, strerror(e), sock);
				s_last_errno = e;
				s_last_log_ms = now_ms;
			}
			return(-1);
		}
		retries = 0;
		offset = offset + sent;
		remain = remain - sent;
	}
	return 0;
}

int net_send_to_socket_client_all(char *send_buf,int iSendLen)
{
    if (g_pProtocolInfo == NULL || send_buf == NULL || iSendLen <= 0) {
        return -1;
    }
    for(int i = 0; i < MAX_NET_CLIENT_NUM;i++)
    {
        if(g_pProtocolInfo->net_client[i].used > 0)
        {
            net_send_data(&g_pProtocolInfo->net_client[i], g_pProtocolInfo->net_client[i].client_sock,send_buf,iSendLen);
        }
    }
    return 0;
}

int net_send_to_local_client(char *send_buf,int iSendLen)
{
    if (g_pProtocolInfo == NULL || send_buf == NULL || iSendLen <= 0) {
        return -1;
    }
    for(int i = 0; i < MAX_NET_CLIENT_NUM;i++)
    {
        net_client_t *clinet = &g_pProtocolInfo->net_client[i];
        if(clinet->client_addr[0] == 0 && clinet->client_sock > 0 && clinet->used > 0 && g_pProtocolInfo->iLisFdLocal > 0)
        {
            net_send_data(clinet, clinet->client_sock,send_buf,iSendLen);
        }
    }

    return 0;
}

int nebula_net_has_active_clients(void)
{
    if (g_pProtocolInfo == NULL) {
        return 0;
    }

    for (int i = 0; i < MAX_NET_CLIENT_NUM; i++) {
        if (g_pProtocolInfo->net_client[i].used > 0 &&
            g_pProtocolInfo->net_client[i].client_sock > 0) {
            return 1;
        }
    }
    return 0;
}

net_info_mgr *net_listen_create(int	port)
{
	net_info_mgr	*new;
	int	sock,opt;
    struct  sockaddr_in     addr;

	// Create the handle and setup it's basic config
	new = malloc(sizeof(net_info_mgr));
	if (new == NULL)
		return(NULL);

	memset(new,0, sizeof(net_info_mgr));
	new->iListenFd = -1;
	new->iLisFdLocal = -1;
	g_mutex_init(&new->gMutexMgr);

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock  < 0)
	{
        log_error("nebula TCP listen: socket() failed errno=%d", errno);
        goto lable;
	}
	opt = 1;
	setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&opt,sizeof(int));

	bzero(&addr, sizeof(addr));
	addr.sin_family = AF_INET;

	addr.sin_addr.s_addr = htonl(INADDR_ANY);
    new->unPort = port;
	addr.sin_port = htons((unsigned short)new->unPort);
	if (bind(sock,(struct sockaddr *)&addr,sizeof(addr)) <0)
	{
        log_error("nebula TCP listen: bind() port=%u failed errno=%d", (unsigned int)port, errno);
		close(sock);
        goto lable;
	}

	listen(sock, 128);
    new->iListenFd = sock;

    log_info("TCP server listening on 0.0.0.0:%d fd=%d", new->unPort, sock);

lable:
	return (new);
}


int net_listen_delete(net_info_mgr *pMgr)
{
	if(pMgr != NULL)
	{
        if(pMgr->iListenFd > 0)
            close(pMgr->iListenFd);

        if(pMgr->iLisFdLocal > 0)
            close(pMgr->iLisFdLocal);

        /* Stop all active media send threads before freeing `pMgr`.
         * Otherwise net_send_stream_thread may still access net_client_t,
         * and its cleanup (stream_unreg_client) won't run. */
        for(int i = 0; i < MAX_NET_CLIENT_NUM; i++)
        {
            net_client_t *client = &pMgr->net_client[i];
            if (client->used > 0)
            {
                /* Make sender thread exit its while-loop quickly. */
                client->is_open = 0;
                /* Join sender thread so it can reach its tail unreg_client code. */
                if (client->thread_id > 0)
                {
                    (void)thread_destroy(client->thread_id);
                    client->thread_id = -1;
                }
                (void)net_deinit_client(client);
            }
        }

		g_mutex_clear(&pMgr->gMutexMgr);
		free(pMgr);
		pMgr = NULL;

		return 0;
	}
	return 0;

}
int net_listen_create_local()
{
	int	sock = -1;
    struct sockaddr_un serverAddr;

    /* Create server socket */
    sock = socket(AF_UNIX, SOCK_STREAM, 0);
    if (sock == -1)
    {
        log_error("Failed to create socket");
        return -1;
    }

    /* Set server address info */
    memset(&serverAddr, 0, sizeof(serverAddr));
    serverAddr.sun_family = AF_UNIX;
    strncpy(serverAddr.sun_path, LOCAL_SOCKET_PATH, sizeof(serverAddr.sun_path) - 1);

    /* Bind socket to specified path */
    /* Remove existing socket file if any */
    unlink(LOCAL_SOCKET_PATH);
    if (bind(sock, (struct sockaddr *)&serverAddr, sizeof(serverAddr)) == -1)
    {
		close(sock);
        log_error("Failed to bind socket");
        return -1;
    }

    /* Listen for connections */
    if (listen(sock, 5) == -1)
    {
		close(sock);
        log_error("Failed to listen");
        return -1;
    }

	return sock;
}


/* iSockType: 0=network socket, 1=local socket */
int net_accept_client(net_info_mgr *pMgr, int iSockType, int accept_fd)
{
	int iRecvFd;
	struct sockaddr_in client_addr; /* Local socket struct sockaddr_un has same length, can be reused */
	int addrlen;

	addrlen = sizeof (client_addr);
    if(iSockType == 1)
    {
        struct sockaddr_un local_addr; /* Local socket struct sockaddr_un, same length */
        addrlen = sizeof (local_addr);
        iRecvFd = accept(accept_fd, (struct sockaddr *) &local_addr, (socklen_t *)&addrlen);
    }
    else
    {
        iRecvFd = accept(accept_fd, (struct sockaddr *) &client_addr, (socklen_t *)&addrlen);
    }
	if (iRecvFd != -1 )
	{
        if(iSockType == 0)
        {
            log_info("Client connected: %s:%d", inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port));
        }
		int slot = -1;
		g_mutex_lock(&pMgr->gMutexMgr);
		for (int i = 0; i < MAX_NET_CLIENT_NUM; i++)
		{
			if (pMgr->net_client[i].used == 0)
			{
				slot = i;
				break;
			}
		}
		g_mutex_unlock(&pMgr->gMutexMgr);

		if (slot < 0)
		{
			log_warn("No free net_client slot, closing fd=%d", iRecvFd);
			close(iRecvFd);
			return -1;
		}

		log_debug("New client: index=%d, fd=%d", slot, iRecvFd);
		g_mutex_lock(&pMgr->gMutexMgr);
		pMgr->net_client[slot].used = 1;
		pMgr->net_client[slot].client_sock = iRecvFd;
		pMgr->net_client[slot].index = slot;

		if(iSockType == 0)
		{
			memset (pMgr->net_client[slot].client_addr, 0, 24);
			sprintf (pMgr->net_client[slot].client_addr, "%s", inet_ntoa(client_addr.sin_addr));
		}
		pMgr->net_client[slot].video_talk = 0;
		pMgr->net_client[slot].audio_talk = 0;
		net_client_t * client = &pMgr->net_client[slot];
		client->send_buf = (char *) malloc (NET_PACKET_SEND_BUF_LEN);
		if (NULL == client->send_buf)
		{
			pMgr->net_client[slot].used = 0;
			pMgr->net_client[slot].client_sock = -1;
			g_mutex_unlock(&pMgr->gMutexMgr);
			close(iRecvFd);
			return -1;
		}

		client->recv_buf = (char *) malloc (NET_PACKET_RECV_BUF_LEN);
		if (NULL == client->recv_buf)
		{
			free(client->send_buf);
			client->send_buf = NULL;
			pMgr->net_client[slot].used = 0;
			pMgr->net_client[slot].client_sock = -1;
			g_mutex_unlock(&pMgr->gMutexMgr);
			close(iRecvFd);
			return -1;
		}
		g_mutex_unlock(&pMgr->gMutexMgr);
	}

	return 0;
}


int net_deinit_client (net_client_t * client)
{
	if(client == NULL)
	{
		log_error("Client is NULL");
		return -1;
	}

	log_debug("Deinit client: index=%d", client->index);
	client->used = 0;
	client->thread_id = -1;
	client->is_open = 0;

	if(client->client_sock != -1)
	{
		close(client->client_sock);
		client->client_sock = -1;
	}

	if (NULL != client->send_buf)
	{
		free(client->send_buf);
		client->send_buf = NULL;
	}

	if (NULL != client->recv_buf)
	{
		free(client->recv_buf);
		client->recv_buf = NULL;
	}
    /* TODO: Stop video/audio talk when client disconnects - implement using display/audio services */
    (void)client->video_talk;
    (void)client->audio_talk;
	log_debug("Deinit client completed: index=%d", client->index);

	return 0;
}

int net_recv_req (net_client_t *pClient)
{
	int length = recv (pClient->client_sock, pClient->recv_buf + pClient->recv_len, NET_PACKET_RECV_BUF_LEN - pClient->recv_len, 0);
	if(pClient->recv_len > NET_PACKET_RECV_BUF_LEN -256)
	{
		pClient->recv_len = 0;  
	}
	if (length <= 0)
	{
		log_debug("Client disconnected");
		net_deinit_client(pClient);
	}
	else
	{
        net_deal_asw_packet_ex(pClient,length);
	}

	return 0;
}

int net_listen_and_recv( void * pData)
{
	net_info_mgr *pMgr = (net_info_mgr *)pData;

	int	result;
	fd_set	fds;

	while(THREAD_RUN_CHECK(net_protocol))
	{
        int listen_fd = -1;
        int lis_local_fd = -1;
        int client_fd_snapshot[MAX_NET_CLIENT_NUM];
        int client_used_snapshot[MAX_NET_CLIENT_NUM];
        memset(client_fd_snapshot, -1, sizeof(client_fd_snapshot));
        memset(client_used_snapshot, 0, sizeof(client_used_snapshot));

        g_mutex_lock(&pMgr->gMutexMgr);
        listen_fd = pMgr->iListenFd;
        lis_local_fd = pMgr->iLisFdLocal;
        for (int i = 0; i < MAX_NET_CLIENT_NUM; i++) {
            client_used_snapshot[i] = pMgr->net_client[i].used;
            client_fd_snapshot[i] = pMgr->net_client[i].client_sock;
        }
        g_mutex_unlock(&pMgr->gMutexMgr);

		int iMaxFd = -1;
		FD_ZERO(&fds);
        
        if(listen_fd > 0)
        {
            iMaxFd =  listen_fd > iMaxFd ? listen_fd : iMaxFd;
            FD_SET(listen_fd, &fds);
        }

        if(lis_local_fd > 0)
        {
            iMaxFd =  lis_local_fd > iMaxFd ? lis_local_fd : iMaxFd;
            FD_SET(lis_local_fd, &fds);
        }

		for (int i = 0; i < MAX_NET_CLIENT_NUM; i++)
		{
			if(client_used_snapshot[i] != 0 && client_fd_snapshot[i] >= 0)
			{
				iMaxFd =  client_fd_snapshot[i] > iMaxFd ? client_fd_snapshot[i] : iMaxFd;
				FD_SET(client_fd_snapshot[i], &fds);
			}
		}

        if (iMaxFd < 0) {
            usleep(1000);
            continue;
        }

		result = 0;
		struct	timeval selectTimer = {.tv_sec = 4,
										.tv_usec = 0};
		result = select(iMaxFd + 1, &fds, 0, 0,&selectTimer);

		if (result < 0)
		{
			log_error("Select failed");
			return -1;
		}
		else if (result == 0)
		{
			continue;
		}

		if(listen_fd >= 0 && FD_ISSET(listen_fd, &fds))
		{
            log_debug("nebula: incoming TCP connection on port %d", pMgr->unPort);
			net_accept_client(pMgr,0,listen_fd);
		}
        else if(lis_local_fd >= 0 && FD_ISSET(lis_local_fd, &fds))
		{
            log_info("incoming local socket connection");
			net_accept_client(pMgr,1,lis_local_fd);
		}
		else
		{
			for (int i = 0; i < MAX_NET_CLIENT_NUM; i++)
			{
                if(client_used_snapshot[i] == 0 ||
                   client_fd_snapshot[i] < 0 ||
                   !FD_ISSET(client_fd_snapshot[i], &fds))
				{
					continue;
				}
				net_recv_req (&pMgr->net_client[i]);
			}
		}
	}

	return 0;
}

int nebula_network_server_init(void)
{
    if (s_nebula_server_inited) {
        return 0;
    }

	g_pProtocolInfo = net_listen_create(NEBULA_NET_LISTEN_PORT);
	if(g_pProtocolInfo == NULL)
	{
		log_error("Failed to create network listener");
		return -1;
	}

    g_pProtocolInfo->iLisFdLocal = net_listen_create_local();

    for(int i = 0; i < MAX_NET_CLIENT_NUM;i++)
    {
        g_mutex_init(&g_pProtocolInfo->net_client[i].mutex);
        g_mutex_init(&g_pProtocolInfo->net_client[i].audio_mutex);
        g_pProtocolInfo->net_client[i].audio_uplink_handle = -1;
    }
	THREAD_RUN_START(net_protocol, net_listen_and_recv, g_pProtocolInfo, -1, -1);
    if (net_common_init() != 0) {
        net_listen_delete(g_pProtocolInfo);
        g_pProtocolInfo = NULL;
        return -1;
    }
    s_nebula_server_inited = 1;

	return 0;
}

int nebula_protocol_init(void)
{
	http_server_init();
	
	g_pProtocolInfo = net_listen_create(NEBULA_NET_LISTEN_PORT);
	if(g_pProtocolInfo == NULL)
	{
		log_error("Failed to create network listener");
		return -1;
	}

    g_pProtocolInfo->iLisFdLocal = net_listen_create_local();

    for(int i = 0; i < MAX_NET_CLIENT_NUM;i++)
    {
        g_mutex_init(&g_pProtocolInfo->net_client[i].mutex);
        g_mutex_init(&g_pProtocolInfo->net_client[i].audio_mutex);
        g_pProtocolInfo->net_client[i].audio_uplink_handle = -1;
    }
	THREAD_RUN_START(net_protocol, net_listen_and_recv, g_pProtocolInfo, -1, -1);
    net_common_init();
    s_nebula_server_inited = 1;

	return 0;
}

void nebula_net_clients_reset_audio_talk_gate(void)
{
    if (g_pProtocolInfo == NULL) {
        return;
    }
    for (int i = 0; i < MAX_NET_CLIENT_NUM; i++) {
        if (g_pProtocolInfo->net_client[i].used != 0) {
            g_pProtocolInfo->net_client[i].audio_talk = 0;
            nebula_talk_audio_uplink_stop(&g_pProtocolInfo->net_client[i]);
        }
    }
}

int nebula_server_deinit(void)
{
    log_info("[IPC-TEARDOWN] nebula_server_deinit: begin");
    /* Deinit common/alarm callbacks first so alarm_mgr_th cannot race into
     * net_MSG_CALLBACK -> net_send_to_socket_client_all after socket manager is freed. */
    net_common_deinit();
    log_info("[IPC-TEARDOWN] nebula_server_deinit: net_common_deinit done");

    net_protocol_wake_blocking_io(g_pProtocolInfo);
    /* Stop socket protocol loop first to avoid racing with deinit/notification close. */
    log_info("[IPC-TEARDOWN] nebula_server_deinit: THREAD_RUN_STOP net_protocol begin");
    THREAD_RUN_STOP(net_protocol);
    log_info("[IPC-TEARDOWN] nebula_server_deinit: THREAD_RUN_STOP net_protocol done");
    if (g_pProtocolInfo) {
        for(int i = 0; i < MAX_NET_CLIENT_NUM; i++)
        {
            g_mutex_clear(&g_pProtocolInfo->net_client[i].mutex);
            g_mutex_clear(&g_pProtocolInfo->net_client[i].audio_mutex);
        }
	    net_listen_delete(g_pProtocolInfo);
        g_pProtocolInfo = NULL;
    }
    s_nebula_server_inited = 0;

    log_info("[IPC-TEARDOWN] nebula_server_deinit: done");
	return 0;
}

static void net_protocol_wake_blocking_io(net_info_mgr *pMgr)
{
    if (pMgr == NULL) {
        return;
    }

    int listen_fd = -1;
    int lis_local_fd = -1;
    int client_fd[MAX_NET_CLIENT_NUM];
    memset(client_fd, -1, sizeof(client_fd));

    g_mutex_lock(&pMgr->gMutexMgr);
    listen_fd = net_take_fd_locked(&pMgr->iListenFd);
    lis_local_fd = net_take_fd_locked(&pMgr->iLisFdLocal);
    for (int i = 0; i < MAX_NET_CLIENT_NUM; i++) {
        client_fd[i] = net_take_fd_locked(&pMgr->net_client[i].client_sock);
    }
    g_mutex_unlock(&pMgr->gMutexMgr);

    if (listen_fd > 0) {
        shutdown(listen_fd, 2);
        close(listen_fd);
    }
    if (lis_local_fd > 0) {
        shutdown(lis_local_fd, 2);
        close(lis_local_fd);
    }
    for (int i = 0; i < MAX_NET_CLIENT_NUM; i++) {
        if (client_fd[i] > 0) {
            shutdown(client_fd[i], 2);
            close(client_fd[i]);
        }
    }
}

static int net_take_fd_locked(int *fd_slot)
{
    int fd = -1;
    if (fd_slot) {
        fd = *fd_slot;
        *fd_slot = -1;
    }
    return fd;
}

int nebula_network_server_deinit(void)
{
    if (!s_nebula_server_inited) {
        return 0;
    }
    return nebula_server_deinit();
}

int nebula_network_server_inited(void)
{
    return s_nebula_server_inited;
}


