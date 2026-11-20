// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/runtime/console.
 *
 * Console interface definitions.
 * - Provides debug console with command registration and execution.
 * - Supports colored output and interactive shell mode.
 */

#ifndef FRAMEWORK_CONSOLE_H
#define FRAMEWORK_CONSOLE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "runtime_error.h"

/* ============================================================================
 * Macro Definitions
 * ============================================================================ */

/* Console font color codes */
#define CONSOLE_ERROR_COLOR     "\033[40;31m"   /* Red on black */
#define CONSOLE_WARN_COLOR      "\033[40;33m"   /* Yellow on black */
#define CONSOLE_MSG_COLOR       "\033[40;32m"   /* Green on black */
#define CONSOLE_DEBUG_COLOR     "\033[40;37m"   /* White on black */
#define CONSOLE_INPUT_COLOR     "\033[40;36m"   /* Cyan on black */
#define CONSOLE_HIGHLIGHT_COLOR "\033[1m"       /* Bold */
#define CONSOLE_MODE_OFF        "\033[0m"       /* Reset */

/* Print helper macros */
#define console_warn(format, args...) \
    do { console_print(CONSOLE_WARN_COLOR, "WARN", CONSOLE_WARN_COLOR, __FUNCTION__, format, ##args); } while(0)

#define DEBUG_HERE \
    do { console_print(CONSOLE_WARN_COLOR, "DEBUG", CONSOLE_WARN_COLOR, __FUNCTION__, "in line %d\n", __LINE__); } while(0);

/* Command parameter limits */
#define COMMAND_STRING_LEN_MAX  32              /* Maximum command string length */
#define COMMAND_PARAMS_NUM_MAX  16              /* Maximum number of parameters */
#define COMMAND_PARAMS_LEN_MAX  256             /* Maximum parameter length */

/* ============================================================================
 * Type Definitions
 * ============================================================================ */

/**
 * @brief Command packet structure.
 */
typedef struct {
    int n;                                      /* Number of parameters */
    char cmd[COMMAND_STRING_LEN_MAX];           /* Command string */
    char p[COMMAND_PARAMS_NUM_MAX][COMMAND_PARAMS_LEN_MAX]; /* Parameter array */
} command_pkt;

/**
 * @brief Command handler function type.
 * @param pParams  Command packet containing command and parameters.
 * @param pcAck    Buffer for response message.
 * @return 0 on success, negative error code on failure.
 */
typedef int (*FN_COMMAND)(const command_pkt *pParams, char *pcAck);

/* ============================================================================
 * Function Declarations
 * ============================================================================ */

/**
 * @brief Initialize console module.
 * @details Starts the console thread and loads command definitions from file.
 * @param pCMDPath  Path to command definition file (optional, NULL for default).
 * @return 0 on success, negative error code on failure.
 */
int console_init(const char *pCMDPath);

/**
 * @brief Deinitialize console module.
 * @details Stops the console thread and releases resources.
 * @return 0 on success, negative error code on failure.
 */
int console_deinit(void);

/**
 * @brief Print formatted message to console.
 * @param pcTitleColor   Color code for title.
 * @param pcTitle        Title string.
 * @param pcStringColor  Color code for message body.
 * @param pcSubTitle     Subtitle string (typically function name).
 * @param pcFormat       Printf-style format string.
 * @return 0 on success, negative error code on failure.
 */
int console_print(const char *pcTitleColor, const char *pcTitle,
    const char *pcStringColor, const char *pcSubTitle, const char *pcFormat, ...);

/**
 * @brief Enter console command processing loop.
 * @details Blocks and waits for commands from stdin, processes them.
 * @return 0 on success, negative error code on failure.
 */
int console_loop(void);

/**
 * @brief Register a command handler.
 * @param pcCommand   Command string to register.
 * @param fnFunction  Handler function to call when command is entered.
 * @param pcHelp      Help text for the command.
 * @return 0 on success, negative error code on failure.
 */
int console_cmd_register(const char *pcCommand, FN_COMMAND fnFunction, const char *pcHelp);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_CONSOLE_H */
