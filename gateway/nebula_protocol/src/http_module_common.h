// SPDX-License-Identifier: Apache-2.0
/*
 * Copyright (C) 2025 Guangzhou Anyka Microelectronics Co., Ltd.
 *
 * This file is part of Celestia/framework/gateway/nebula_protocol.
 *
 * HTTP module common interface.
 * - Provides HTTP command parsing and processing functions.
 * - Handles various HTTP API endpoints for device control.
 */

#ifndef FRAMEWORK_HTTP_MODULE_COMMON_H
#define FRAMEWORK_HTTP_MODULE_COMMON_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Parse HTTP server command.
 * @param strJSONIn Input JSON string.
 * @param strCMDOut Output command string.
 * @return 0 on success, negative error code on failure.
 */
int http_server_parse_cmd(const char *json_in, char *cmd_out);

/**
 * @brief Parse JSON and generate response.
 * @param pcJson Input JSON string.
 * @param pCmd Command string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_server_parse_json(const char *pcJson, const char *pCmd, char *pSendOut, int *OutLen);

/**
 * @brief Parse PTZ control command from JSON.
 * @param pcJson Input JSON string.
 * @param pCmd Output command pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_ptz_ctrl_parse(const char *pcJson, int *pCmd);

/**
 * @brief Parse PTZ goto command from JSON.
 * @param pcJson Input JSON string.
 * @param pType Output type pointer.
 * @param dx Output X coordinate pointer.
 * @param dy Output Y coordinate pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_ptz_goto_parse(const char *pcJson, int *pType, double *dx, double *dy);

/**
 * @brief Execute PTZ goto UV operation.
 * @param dx X coordinate.
 * @param dy Y coordinate.
 * @return 0 on success, negative error code on failure.
 */
int http_module_ptz_goto_uv(double dx, double dy);

/**
 * @brief Parse FOV (Field of View) from JSON.
 * @param pcJson Input JSON string.
 * @param dh Output horizontal FOV pointer.
 * @param dv Output vertical FOV pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_fov_parse(const char *pcJson, double *dh, double *dv);

/**
 * @brief Parse audio play command from JSON.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_parse_audio_play(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get video parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_video_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set video parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_video_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get PTZ parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_ptz_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set PTZ parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_ptz_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get motion tracker parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_get_MT(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set motion tracker parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_set_MT(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get ISP parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_isp_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set ISP parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_isp_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get cloud parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_cloud_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set cloud parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_cloud_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set log filter via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_log_set_filter(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Control PTZ via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_ptz_ctrl(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief PTZ goto operation via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_ptz_goto(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get network mode via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_network_mode(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set network mode via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_network_mode(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get device information via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_dev_info(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set device information via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_dev_info(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Reboot device via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_reboot(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get OSD parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_get_osd(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set OSD parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_set_osd(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get watchdog parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_watch_dog(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set watchdog parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_watch_dog(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set face recognition enable via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_set_face_recoginize_enable(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get face recognition enable status via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_get_face_recoginize_enable(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Delete face recognition entry via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_set_del_face_recoginize(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Modify face recognition entry via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_module_set_mod_face_recoginize(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get audio parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_audio_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set audio parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_audio_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get audio output parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_audio_out(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set audio output parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_audio_out(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get VAD output parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_vad_out(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set VAD output parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_vad_out(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get cry detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_cry_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set cry detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_cry_param(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get motion detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_motion_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set motion detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_motion_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get human detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_human_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set human detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_human_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get face detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_face_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set face detection parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_face_detect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get video effect parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_video_effect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set video effect parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_video_effect(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Parse video play command from JSON.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_parse_video_play(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set media talk parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_media_talk(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get screen resolution via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_screen_resolution(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set link server information via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_link_server_info(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Get LED control parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_get_led_ctrl(const char *pcJson, char *pSendOut, int *OutLen);

/**
 * @brief Set LED control parameters via HTTP.
 * @param pcJson Input JSON string.
 * @param pSendOut Output buffer.
 * @param OutLen Output length pointer.
 * @return 0 on success, negative error code on failure.
 */
int http_set_led_ctrl(const char *pcJson, char *pSendOut, int *OutLen);

#ifdef __cplusplus
}
#endif

#endif /* FRAMEWORK_HTTP_MODULE_COMMON_H */
