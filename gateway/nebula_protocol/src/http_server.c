
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <pthread.h>
#include <errno.h>

#include <unistd.h> 
#include <sys/file.h>
#include <netinet/in.h> 
#include <arpa/inet.h> 
#include <netdb.h>
#include <sys/socket.h> 
#include <netdb.h>
#include <sys/time.h>

#include "system_thread.h"
#include "cJSON.h"
#include "http_module_common.h"
#include "nebula_protocol.h"
#include "log.h"

#define LOG_TAG "HTTP_SERVER"




#define HTTP_PACKET_MAX_LEN		1024000

#define http_strcmp_len(cmd1,cmd2,cmdlen) (strcmp(cmd1,cmd2) == 0 && cmdlen == strlen(cmd1))

THREAD_RUN_DEF(http_server);

typedef struct {
	int	port;
	int serverSock;
	int clientSock;
	
	time_t startTime;
	struct timeval TimeOut; // ms
	char clientAddr[24];

	char *pBuff;    /* Buffer for receiving data */
	int iDataLen;
	int iFindPos;
	int iClientPort;
} http_server_info;




static http_server_info *gServerInfo = NULL;
static pthread_mutex_t g_http_sock_lock = PTHREAD_MUTEX_INITIALIZER;


int http_find_end_index();
int http_server_parse_cmd(const char *json_in, char *cmd_out);
int http_server_deinit(void);
static void http_server_wake_blocking_io(void);
static int http_server_take_fd_locked(int *slot);
static void http_server_close_fd(int fd);


int http_server_parse_json(const char *pcJson,const char *pCmd,char *pSendOut,int *OutLen);



int http_server_recv_data(int client_sock)
{
	int numBytes;
	int buflen = HTTP_PACKET_MAX_LEN-gServerInfo->iDataLen;
	char *pBuff = gServerInfo->pBuff+gServerInfo->iDataLen;


	numBytes = read(client_sock, pBuff, buflen);
	if(numBytes > 0)
	{
		gServerInfo->iDataLen += numBytes;
		gServerInfo->pBuff[gServerInfo->iDataLen] = '\0';

		http_find_end_index();
		return numBytes;
	}
	if (numBytes == -1 && errno == EINTR)
	{
		log_warn("Read interrupted");
		return 0;
	}
	else
	{
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		return -1;
	}
	return 0;
}

static int http_server_take_fd_locked(int *slot)
{
    int fd = -1;
    if (slot) {
        fd = *slot;
        *slot = -1;
    }
    return fd;
}

static void http_server_close_fd(int fd)
{
    if (fd >= 0) {
        shutdown(fd, 2);
        close(fd);
    }
}

http_server_info *http_server_create(int	port)
{
	http_server_info	*new;
	int	sock,opt;
    struct  sockaddr_in     addr;

	/*
	** Create the handle and setup it's basic config
	*/
	new = malloc(sizeof(http_server_info));
	if (new == NULL)
		return(NULL);
	
	memset(new,0, sizeof(http_server_info));
	
	new->port = port;
	

	sock = socket(AF_INET, SOCK_STREAM, 0);
	if (sock  < 0)
	{
		free(new);
		return(NULL);
	}
	opt = 1;
	setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (char*)&opt,sizeof(int));

	new->serverSock = sock;
	bzero(&addr, sizeof(addr));
	addr.sin_family = AF_INET;

	addr.sin_addr.s_addr = htonl(INADDR_ANY);

	addr.sin_port = htons((unsigned short)new->port);
	if (bind(sock,(struct sockaddr *)&addr,sizeof(addr)) <0)
	{
		close(sock);
		free(new);
		return(NULL);
	}
	
	listen(sock, 128);
	new->startTime = time(NULL);
	new->clientSock = -1;

	new->pBuff = malloc(HTTP_PACKET_MAX_LEN);
	if (new->pBuff == NULL)
	{
		log_error("Failed to allocate receive buffer");
		close(sock);
		free(new);
		return(NULL);
	}
	return(new);
}

int http_request_scan( )
{

	int	result,addrLen;
	char *ipaddr;
	int server_fd = -1;
	int client_fd = -1;

	fd_set	fds;
	struct  sockaddr_in     addr;


	pthread_mutex_lock(&g_http_sock_lock);
	server_fd = gServerInfo->serverSock;
	client_fd = gServerInfo->clientSock;
	pthread_mutex_unlock(&g_http_sock_lock);

	int iMaxFd = -1;
	FD_ZERO(&fds);

	if (server_fd >= 0) {
		iMaxFd =  server_fd > iMaxFd ? server_fd : iMaxFd;
		FD_SET(server_fd, &fds);
	}
	//printf("fun:%s line:%d request->clientSock:%d \n",__FUNCTION__,__LINE__,gServerInfo->clientSock);
	if(client_fd >= 0)
	{
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		iMaxFd =  client_fd > iMaxFd ? client_fd : iMaxFd;
		FD_SET(client_fd, &fds);
	}
	if (iMaxFd < 0)
	{
		usleep(1000);
		return 0;
	}

	result = 0;


	struct	timeval selectTimer = {.tv_sec = 10,
									.tv_usec = 0};
	result = select(iMaxFd + 1, &fds, 0, 0,&selectTimer);

	if (result < 0)
	{
		log_error("Select failed");
		return -1;
	}
	else if (result == 0)
	{
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		return 0;
	}

	if(server_fd >= 0 && FD_ISSET(server_fd, &fds))
	{
	
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		if(client_fd < 0)
		{
			//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
			bzero(&addr, sizeof(addr));
			addrLen = sizeof(addr);
			int accepted_fd = accept(server_fd,(struct sockaddr *)&addr, (unsigned int*)&addrLen);
			if (accepted_fd >= 0) {
				int adopted = 0;
				ipaddr = inet_ntoa(addr.sin_addr);
				pthread_mutex_lock(&g_http_sock_lock);
				if (gServerInfo->clientSock < 0) {
					gServerInfo->clientSock = accepted_fd;
					adopted = 1;
					if (ipaddr)
						snprintf(gServerInfo->clientAddr, sizeof(gServerInfo->clientAddr),
						         "%s", ipaddr);
					gServerInfo->iClientPort =  htons(addr.sin_port);
				} else {
					http_server_close_fd(accepted_fd);
				}
				pthread_mutex_unlock(&g_http_sock_lock);
				if (adopted) {
					client_fd = accepted_fd;
				}
			}
			//printf("fun:%s line:%d request->clientSock:%d port:%d \n",__FUNCTION__,__LINE__,gServerInfo->clientSock,htons(addr.sin_port));
		}
		else /* Close the old connection */
		{
			int iClientSockTmp = accept(server_fd,(struct sockaddr *)&addr, (unsigned int*)&addrLen);
			if (iClientSockTmp >= 0) {
				int old_fd = -1;
				ipaddr = inet_ntoa(addr.sin_addr);
				pthread_mutex_lock(&g_http_sock_lock);
				old_fd = gServerInfo->clientSock;
				gServerInfo->clientSock = iClientSockTmp;
				if (ipaddr)
					snprintf(gServerInfo->clientAddr, sizeof(gServerInfo->clientAddr),
					         "%s", ipaddr);
				gServerInfo->iClientPort =  htons(addr.sin_port);
				pthread_mutex_unlock(&g_http_sock_lock);
				if (old_fd >= 0 && old_fd != iClientSockTmp)
					http_server_close_fd(old_fd);
				client_fd = iClientSockTmp;
			}
			//printf("fun:%s line:%d kill ipaddr:%s port:%d  \n",__FUNCTION__,__LINE__,ipaddr,htons(addr.sin_port));
			
			//iClientSock = accept(server->serverSock,(struct sockaddr *)&addr, (u_int*)&addrLen);
		}
	}

	if(client_fd >= 0)
	{
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		if(!FD_ISSET(client_fd, &fds))
		{
		
			//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
			return 0;
		}
		//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
		int iRet = http_server_recv_data(client_fd);
		if(iRet < 0)
		{
			//printf("fun:%s line:%d \n",__FUNCTION__,__LINE__);
			pthread_mutex_lock(&g_http_sock_lock);
			if (gServerInfo->clientSock == client_fd)
			{
				int fd_to_close = http_server_take_fd_locked(&gServerInfo->clientSock);
				pthread_mutex_unlock(&g_http_sock_lock);
				http_server_close_fd(fd_to_close);
			}
			else
			{
				pthread_mutex_unlock(&g_http_sock_lock);
			}
			return -1;
		}
	}
	else
	{
		return 0;
	}

	return 0;
}

int http_send_data(int sock,char *pDate,int iDataSize)
{
	int remain = iDataSize, sent = 0 ,offset = 0;
	while(remain)
	{
		sent = send(sock, pDate + offset, remain, 0);

		if (sent < 0)
		{
			log_error("Send failed");
			return(-1);
		}
		offset = offset + sent;
		remain = remain - sent;
	}
	return 0;
}
int http_handle_respone(char *pDate,int iDataSize)
{

	char httphead[1024] = {0};
	int iLen = sprintf(httphead,"HTTP/1.0 200 OK\r\n"
					"Content-Type: application/json\r\n"
					"Content-Length: %d\r\n\r\n"
					,iDataSize);
	
	http_send_data(gServerInfo->clientSock,httphead, iLen);
	if(pDate != NULL && iDataSize > 0)
		http_send_data(gServerInfo->clientSock,pDate,iDataSize);
	//printf("fun:%s line:%d send end. \n",__FUNCTION__,__LINE__);
	return 0;
}
int http_handle_request(char*pData, int iDataSize)
{
	char *pStr = strstr(pData,"\r\n\r\n{");
	if(pStr == NULL)
	{
		//no data
		http_handle_respone(NULL,0);
		return -1;
	}
	
	char *pstr = "Content-Length:";
	char *pContent_len = strstr(pData,pstr);
	int iContentLen = 0;
	if(pContent_len)
	{
		iContentLen = atoi(pContent_len + strlen(pstr));
	}
	
	char cmd[64] = {0};

	/* char buff[1024*128] = {0}; // Temporarily increased */
    char* buff = (char*)malloc(1024*128);
    if (NULL == buff)
    {
        log_error("Failed to allocate buffer");
        return -1;
    }
    

	char send[2048] = {0};
	int sendlen = 2048;
	if(iContentLen > 0)
	{
		memcpy(buff,pData + iDataSize - iContentLen+1,iContentLen);
		int iRet = http_server_parse_cmd(buff, cmd);
		if(iRet == 0)
		{
			http_server_parse_json(buff,cmd,send,&sendlen);
			http_handle_respone(send,sendlen);
		}
		else
		{	
			http_handle_respone(NULL,0);
		}
	}

    if (buff)
    {
        free(buff);
        buff = NULL;
    }
    
	return 0;
}



int http_find_end_index()
{
	char *pStr = NULL;
	int iMove = 0;
	char *pPacketStart = gServerInfo->pBuff;
	char *pFindStart = NULL;
	int iDealLen = 0;
	do
	{
		pFindStart = gServerInfo->pBuff + gServerInfo->iFindPos;
		pStr = strstr(pFindStart,"}\r\n\r\n");
		if(pStr)
		{
			int iLen = pStr+4 - pPacketStart;
			http_handle_request(pPacketStart, iLen);

			gServerInfo->iFindPos += iLen;
			gServerInfo->iDataLen -= iLen;
			iMove = 1;
			iDealLen += iLen;
			pPacketStart = gServerInfo->pBuff + iDealLen;
		}
		if(gServerInfo->iFindPos >= gServerInfo->iDataLen)
		{
			break;
		}
			
	}while( pStr != NULL);

	//printf("fun:%s line:%d do while out. \n",__FUNCTION__,__LINE__);
	if(iMove && gServerInfo->iDataLen > 0)
	{
		memmove(gServerInfo->pBuff,gServerInfo->pBuff + iDealLen,gServerInfo->iDataLen );
		gServerInfo->pBuff[gServerInfo->iDataLen] = '\0';
	}
	
	gServerInfo->iFindPos = gServerInfo->iDataLen > 3 ? gServerInfo->iDataLen - 3 : 0;

	return 0;
}


int http_server_process_thread(void *pParam)
{

	int result;

	while(THREAD_RUN_CHECK(http_server))
	{
		result = http_request_scan();
		if (result == 0)
		{
			//printf("httpdReadRequest Timeout ... \n");
			continue;
		}
		usleep(1000);
	}

	return 0;
}




int http_server_init()
{
	if (gServerInfo != NULL) {
		/* Defensive: ensure stale server resources are released before re-init. */
		http_server_deinit();
	}

	gServerInfo = http_server_create(80);

	if (gServerInfo == NULL)
	{
		log_error("Failed to create HTTP server");
		return NEBULA_PROTOCOL_ERROR_OPERATION_FAILED;
	}
	gServerInfo->TimeOut.tv_sec = 5;
	gServerInfo->TimeOut.tv_usec = 0;
	gServerInfo->clientSock = -1;

	THREAD_RUN_START(http_server,http_server_process_thread,NULL,512*1024,0);
	
    return NEBULA_PROTOCOL_OK;
}

int http_server_deinit()
{
	if(thread_run_http_server != 0)
	{
		thread_run_http_server = 0;
		http_server_wake_blocking_io();
		if (thread_handle_http_server >= 1)
			thread_destroy(thread_handle_http_server);
		thread_handle_http_server = 0;
	}

	if (gServerInfo == NULL) {
		return NEBULA_PROTOCOL_OK;
	}

	http_server_wake_blocking_io();

	if (gServerInfo->pBuff != NULL) {
		free(gServerInfo->pBuff);
		gServerInfo->pBuff = NULL;
	}

	free(gServerInfo);
	gServerInfo = NULL;

    return NEBULA_PROTOCOL_OK;
}

static void http_server_wake_blocking_io(void)
{
	int server_fd = -1;
	int client_fd = -1;

	if (gServerInfo == NULL) {
		return;
	}

	pthread_mutex_lock(&g_http_sock_lock);
	server_fd = http_server_take_fd_locked(&gServerInfo->serverSock);
	client_fd = http_server_take_fd_locked(&gServerInfo->clientSock);
	pthread_mutex_unlock(&g_http_sock_lock);

	http_server_close_fd(client_fd);
	http_server_close_fd(server_fd);
}

/* ============================================================================
 * Nebula HTTP Wrapper Functions (ops pattern interface)
 * ============================================================================ */

int nebula_http_init(void)
{
    return http_server_init();
}

int nebula_http_server_inited(void)
{
    return gServerInfo != NULL;
}

int nebula_http_deinit(void)
{
    return http_server_deinit();
}

int nebula_http_start(void)
{
    /* HTTP server starts automatically on init */
    return NEBULA_PROTOCOL_OK;
}

int nebula_http_stop(void)
{
    /* HTTP server stops on deinit */
    return NEBULA_PROTOCOL_OK;
}






