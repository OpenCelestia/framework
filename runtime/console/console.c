// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/console.
 *
 * Console command interface implementation.
 * - Provides command registration and execution via named pipes.
 * - Supports dynamic command link creation.
 */

#include "console.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdarg.h>
#include <ctype.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/time.h>
#include <errno.h>
#include "runtime.h"

#define COMMAND_LINK_SEND_PIPE	"/tmp/cmd_link_snd"
#define COMMAND_LINK_ACK_PIPE	"/tmp/cmd_link_ack"
#define COMMAND_LINK_PATH		"/usr/bin/command_link"

typedef struct
{
	char 		*pcCommand;
	FN_COMMAND 	fnFunction;
	char 		*pcHelp;
}CONSOLE_COMMAND;

#define MAX_CONSOLE_CMD_NUM 64

void * pConsoleCmdArray[MAX_CONSOLE_CMD_NUM] = {NULL};

static int g_nConsoleCmdIndex = 0;
static const char *pCMDPathLocal = NULL;

static int console_cmd_create_cmd_link(const char *pcName)
{
	if (pcName == NULL || pCMDPathLocal == NULL) {
		return RUNTIME_ERROR_INVALID_PARAM;
	}

	char cPath[128] = {0};
	if (snprintf(cPath, sizeof(cPath), "%s/%s", pCMDPathLocal, pcName) < 0) {
		return RUNTIME_ERROR_OPERATION_FAILED;
	}
	unlink(cPath);

	if (symlink(COMMAND_LINK_PATH, cPath) < 0)
	{
		printf("errno=%d\n",errno);
		char * mesg = strerror(errno);
		printf("pcName : %s msg : %s\n",pcName,mesg);
		return RUNTIME_ERROR_IO;
	}

	return RUNTIME_OK;
}

int console_cutto_console(const command_pkt *pParams,char *pcAck)
{
	#if 1

	console_warn("Current tty:%s \n",pParams->p[15]);

	freopen(pParams->p[15],"w",stdout);

	console_warn("%s success\n", __FUNCTION__);
	sprintf(pcAck, "%s Current tty:%s \n",__FUNCTION__, pParams->p[15]);
	#endif

	return RUNTIME_OK;
}

/**
 * @brief Print formatted message to console with color support.
 * @param pcTitleColor   ANSI color code for title.
 * @param pcTitle        Title string (e.g., "WARN", "ERROR").
 * @param pcStringColor  ANSI color code for message body.
 * @param pcSubTitle     Subtitle string (typically function name).
 * @param pcFormat       Printf-style format string.
 * @return 0 on success.
 */
int console_print(const char *pcTitleColor,const char *pcTitle,
	const char *pcStringColor,const char *pcSubTitle,const char *pcFormat, ...)
{
	va_list ap;

	if(pcTitle && pcTitleColor)
	{
		printf("%s%s%s:",CONSOLE_HIGHLIGHT_COLOR,pcTitleColor,pcTitle);
	}

	printf("%s%s",CONSOLE_MODE_OFF,pcStringColor);
	if(pcSubTitle)
	{
		printf("%s:",pcSubTitle);
	}

	va_start(ap, pcFormat);
	vprintf(pcFormat, ap);
	va_end(ap);

	printf(CONSOLE_INPUT_COLOR);

	return RUNTIME_OK;
}

/**
 * @brief Enter console command processing loop.
 * @details Blocks and waits for commands via named pipes, executes registered handlers.
 * @return 0 on success, negative error code on failure.
 */
int console_loop(void)
{
	int fdSnd,fdAck;
	int ret;
	command_pkt pktCmd;

	CONSOLE_COMMAND *pstThis = NULL;
	static char pcAck[1024*1];

	fd_set readfds;
	struct timeval tv;

	while(1)
	{
		fdSnd = open(COMMAND_LINK_SEND_PIPE,O_RDONLY);
		if(fdSnd < 0)
		{
			console_warn("Can not Open snd link:%s,ret=%d\n",COMMAND_LINK_SEND_PIPE,fdSnd);
			return RUNTIME_ERROR_IO;
		}

		FD_ZERO(&readfds);
		FD_SET(fdSnd, &readfds);
		tv.tv_sec = 3;
		tv.tv_usec = 0;
		ret = select(fdSnd+1, &readfds, NULL, NULL, &tv);
		if(ret < 0)
		{
			console_warn("select error:%d\n",ret);
			sleep(1);
			continue;
		}

		if(ret == 0)
		{
			console_warn("select timeout\n");
			sleep(1);
			continue;
		}

		ret = read(fdSnd,&pktCmd,sizeof(pktCmd));
		if(ret <= 0)
		{
			sleep(1);
			continue;
		}

		close(fdSnd);
		fdSnd = 0;

		pstThis = NULL;

		int i = 0;
		for(i = 0;i < MAX_CONSOLE_CMD_NUM;i++)
		{
			CONSOLE_COMMAND *pCommand = (CONSOLE_COMMAND *)(pConsoleCmdArray[i]);
			if(pCommand == NULL)
			{
				continue;
			}
			if(strcmp(pCommand->pcCommand,pktCmd.cmd) == 0)
			{
				pstThis = pCommand;
				break;
			}
		}

		memset(pcAck,0,sizeof(pcAck));
		sprintf(pcAck,"no reply\n");
		if(pstThis == NULL)
		{
			sprintf(pcAck,"No Such Command! try 'ak-console-cmd-print'.\n");
		}
		else
		{
			pstThis->fnFunction(&pktCmd,pcAck);
		}

		fdAck = open(COMMAND_LINK_ACK_PIPE,O_WRONLY);
		if(fdAck < 0)
		{
			console_warn("Can not Open ack link:%s,ret=%d\n",COMMAND_LINK_ACK_PIPE,fdAck);
			return RUNTIME_ERROR_IO;
		}

		ret = write(fdAck,pcAck,strlen(pcAck));
		if(ret < strlen(pcAck))
		{
			console_warn("Can not reply strings to command link!\n");
		}
		close(fdAck);
		fdAck = 0;

		sleep(1);
	}

	if(fdSnd)
	{
		close(fdSnd);
	}
	if(fdAck)
	{
		close(fdAck);
	}

	return RUNTIME_OK;
}

/**
 * @brief Register a command handler with the console.
 * @details Creates a symbolic link for the command and stores the handler.
 * @param pcCommand   Command string to register.
 * @param fnFunction  Handler function to call when command is entered.
 * @param pcHelp      Help text describing the command.
 * @return 0 on success, negative error code on failure.
 */
int console_cmd_register(const char *pcCommand,FN_COMMAND fnFunction,const char *pcHelp)
{
	if(pcCommand == NULL || fnFunction == NULL || pcHelp == NULL)
	{
		return RUNTIME_ERROR_INVALID_PARAM;
	}

	if(MAX_CONSOLE_CMD_NUM == g_nConsoleCmdIndex)
	{
		console_warn("command table full (max=%d), cannot register: %s\n", MAX_CONSOLE_CMD_NUM, pcCommand);
		return RUNTIME_ERROR_CLIENT_FULL;
	}
	
	CONSOLE_COMMAND *pstCommand = (CONSOLE_COMMAND *)system_malloc(sizeof(CONSOLE_COMMAND));

	if(pstCommand == NULL)
	{
		console_warn("console_cmd_register Failed!\n");
		return RUNTIME_ERROR_MEMORY;
	}

	pstCommand->fnFunction = fnFunction;
	pstCommand->pcCommand = (char *)pcCommand;
	pstCommand->pcHelp = (char*)pcHelp;

	int ret = console_cmd_create_cmd_link(pcCommand);
	if (ret != RUNTIME_OK) {
		system_free(pstCommand);
		return ret;
	}

	pConsoleCmdArray[g_nConsoleCmdIndex++] = (void *)pstCommand;

	return RUNTIME_OK;
}

/**
 * @brief Initialize console module.
 * @details Creates named pipes for IPC and registers built-in commands.
 * @param pCMDPath  Directory path for command symlinks (NULL for default /tmp).
 * @return 0 on success, negative error code on failure.
 */
int console_init(const char *pCMDPath)
{
	if(pCMDPath == NULL || pCMDPath[0] == '\0')
	{
		pCMDPathLocal = "/tmp";
	}
	else
	{
		pCMDPathLocal = pCMDPath;
	}
	int i = 0;
	for(i = 0;i < MAX_CONSOLE_CMD_NUM;i++)
	{
		pConsoleCmdArray[i] = NULL;
	}

	unlink(COMMAND_LINK_SEND_PIPE);
	unlink(COMMAND_LINK_ACK_PIPE);
	if (mkfifo(COMMAND_LINK_SEND_PIPE,0777) < 0 && errno != EEXIST) {
		return RUNTIME_ERROR_IO;
	}
	if (mkfifo(COMMAND_LINK_ACK_PIPE,0777) < 0 && errno != EEXIST) {
		return RUNTIME_ERROR_IO;
	}

	int ret = console_cmd_register("ak-console-cut",console_cutto_console,"cut to console");
	if (ret != RUNTIME_OK) {
		return ret;
	}

	return RUNTIME_OK;
}

/**
 * @brief Deinitialize console module.
 * @details Frees registered command handlers and cleans up resources.
 * @return 0 on success, negative error code on failure.
 */
int console_deinit(void)
{
	int i = 0;
	for(i = 0;i < MAX_CONSOLE_CMD_NUM;i++)
	{
		if(pConsoleCmdArray[i] != NULL)
		{
			system_free(pConsoleCmdArray[i]);
			pConsoleCmdArray[i] = NULL;
		}
	}

	return RUNTIME_OK;
}


