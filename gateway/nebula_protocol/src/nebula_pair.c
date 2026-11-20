#include <stdlib.h>
#include <sys/types.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <stdio.h>
#include <sys/types.h>
#include <unistd.h>
#include <signal.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <time.h>
//#include <syslog.h>
#include <fcntl.h>
#include <math.h>
#include <sys/prctl.h>

#include <string.h>
#include <errno.h>
#include "multimedia.h"
#include "nebula_protocol.h"
#include "log.h"

#define LOG_TAG "NEBULA_SCAN_PAIR"

#include "network.h"
#include "notification.h"
#include "gthread.h"
#include "system_thread.h"
#include "system_time.h"
#include "system_debug.h"

#include "zxing_scan.h"





enum nebula_link_state
{
	LINK_STATE_QUIT = 0,
	LINK_STATE_INIT = 1,
	LINK_STATE_RESET = 2,
	LINK_STATE_QR_OR_WAV_INFO_GETTING = 3,
	LINK_STATE_RECV_QR_OR_WAV_INFO = 4,
	LINK_STATE_WIFI_CONNECTING = 5,
	LINK_STATE_SERVER_CONNECTING = 6,
	LINK_STATE_SERVER_CONNECTED = 7,
};
#define WIFI_SSID_LEN  33
#define WIFI_PWD_LEN  80

typedef struct
{
    char ssid[WIFI_SSID_LEN];   /**< WiFi SSID */
    int  ssidLen;
    char pwd[WIFI_PWD_LEN];     /**< WiFi password */
    int  pwdLen;
    char extension[256];        /**< Extension info field */
    int extensionLen;
}wifi_info_t;

wifi_info_t g_connect_info = {0};

THREAD_RUN_DEF(pair_th);

int iNetWorkConfigVoiceResult = 0;

enum nebula_link_state eLinkState = LINK_STATE_RESET;
static multimedia_t *g_multimedia = NULL;
static network_t *g_network = NULL;
static notification_t *g_notification = NULL;


char play_path[64] = {"/mnt/tips"};
int nebula_play_file(const char *name)
{
    if (!g_multimedia || !g_multimedia->audio) {
        return NEBULA_PROTOCOL_ERROR_NOT_INIT;
    }
    if (name == NULL) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }

    char str[128] = {0};
    sprintf(str, "%s/%s", play_path, name);
    g_multimedia->audio->play_notice(0, str);

    return NEBULA_PROTOCOL_OK;
}


typedef enum {
	SCAN_STATE_INIT = 0,
	QR_OK = 1,			/**< QR scan successful */
	QR_TIME_OUT = 2,	/**< QR scan timeout */
	WAV_OK = 3,			/**< Audio pairing successful */
	WAV_TIME_OUT = 4,	/**< Audio pairing timeout */
}scan_state;


scan_state enScanState = SCAN_STATE_INIT;


int nebula_parser_wifi_info(char *buf,wifi_info_t *pInfo)
{
    char *ssid = strstr(buf,"S:");
    if( ssid!= NULL)
    {
        ssid = ssid + 2;
        int n = 0;
        for(int i = 0;;i++)
        {
            if(ssid[i] == ';')
            {
                break;
            }
            pInfo->ssid[n++] = ssid[i];
        }
    }
    else
    {
        return -1;
    }

    char *pwd = strstr(buf,"P:");
    if( pwd!= NULL)
    {
        pwd = pwd + 2;
        int n = 0;
        for(int i = 0;;i++)
        {
            if(pwd[i] == ';')
            {
                break;
            }
            pInfo->pwd[n++] = pwd[i];
        }
    }

    return 0;
}


int scan_finished_handle(wifi_info_t *pInfo)
{
    
    nebula_play_file ("TickTick.wav");

    /* Disconnect WiFi before reconnecting */
    if (g_network && g_network->wifi && g_network->wifi->station) {
        g_network->wifi->station->disconnect();
    }
    eLinkState = LINK_STATE_WIFI_CONNECTING;
    if (enScanState == QR_OK)
    {
        
        nebula_play_file ("ScanOK-ConnectingToWiFi.wav");
    }

    log_info("WiFi credentials: ssid=%s, pwd_len=%d", pInfo->ssid, pInfo->pwdLen);

	if(strnlen(pInfo->pwd, WIFI_PWD_LEN-1) > 0 && strnlen(pInfo->pwd, WIFI_PWD_LEN-1) < 8)
	{
		/* Invalid password, play error prompt, skip connection */
		nebula_play_file ("WiFiPwdError-Reinput.wav");
		return -1;
	}
	else
	{
        /* Use the network service WiFi station interface */
        if (g_network && g_network->wifi && g_network->wifi->station) {
            network_wifi_station_config_t config = {0};
            strncpy(config.ssid, pInfo->ssid, sizeof(config.ssid) - 1);
            config.ssid[sizeof(config.ssid) - 1] = '\0';
            strncpy(config.passphrase, pInfo->pwd, sizeof(config.passphrase) - 1);
            config.passphrase[sizeof(config.passphrase) - 1] = '\0';
            config.security_type = 0; /* WPA2 */
            g_network->wifi->station->connect(&config);
        }
		return 0;
	}

}

static int pair_net_work_process(void)
{
    int iTimeOut = 60; /**< Connection timeout in seconds */
    long long iTimeSec = system_get_sys_run_time64() / 1000;
    SYSTEM_CHECK_POINT();
    while(eLinkState == LINK_STATE_WIFI_CONNECTING && ((system_get_sys_run_time64() / 1000 - iTimeSec) < iTimeOut))
    {
        network_wifi_station_state_e state = NETWORK_WIFI_STATION_STATE_DISCONNECTED;
        if (g_network && g_network->wifi && g_network->wifi->station) {
            g_network->wifi->station->get_state(&state);
        }
        if(NETWORK_WIFI_STATION_STATE_CONNECTED == state)
        {
            eLinkState = LINK_STATE_SERVER_CONNECTED;
            nebula_play_file ("ConnectWiFiOK-TryToConnectServer.wav");
            log_info( " pair network done [t: %lld s]", system_get_sys_run_time64() / 1000 - iTimeSec);
			return 0;
        }
        else if(NETWORK_WIFI_STATION_STATE_DISCONNECTED == state)
        {
            // Note: get_state() only returns connection state, not error details
            // Error states (PSK_FAIL, AP_NOT_FOUND) are not available through this API
            // The connection will remain in DISCONNECTED state if it fails
            // For now, we'll continue waiting and let timeout handle the failure
        }
        log_info( " pair network countdown, state = %d [t: %lld s]", state, system_get_sys_run_time64() / 1000 - iTimeSec);
        system_sleep_ms(1000);
    }

	if(system_get_sys_run_time64() / 1000 - iTimeSec >= iTimeOut) /* Connection timeout */
    {   
        nebula_play_file ("NetWorkConnectFail-CheckWifiRightAndCloseRoute.wav");
    }
    
    return -3;
}




static int qr_scan(wifi_info_t *info)
{

	enScanState = SCAN_STATE_INIT;

	//qrscanned info
	char cQrInfo[512]; /// fixme enough??
    long long us;
    int streamer = -1;

	int ret = -1;
	int ic = 0;


    if (!g_multimedia || !g_multimedia->camera) return -1;
    int iRet = g_multimedia->camera->stream_reg_client(1, &streamer, NULL, NULL);
	if(iRet != 0)
	{
		log_error( "iRet = %d \n", iRet);
		return iRet;
	}
	int iCount = 20*5;

    // scanned QR info in loop
    while(eLinkState == LINK_STATE_QR_OR_WAV_INFO_GETTING)
    {
    	if(enScanState == WAV_OK)
    	{
    		ret = 0;
			break;
		}
		if(enScanState == WAV_TIME_OUT)
		{
			ret = -1;
			break;
		}

        media_frame_info_t frame = {0};
        int iScanedLen = 0;

		if(0 != g_multimedia->camera->stream_get_frame(streamer, &frame))
		{
			system_sleep_ms(50);
			continue;
		}
		if(frame.data_len == 0)
		{
			system_sleep_ms(50);
			continue;
		}

		long long llLiveTime = system_get_sys_run_time64() - frame.timestamp;
		/* Discard frames older than 2 seconds */
		if(llLiveTime > 2000 && iCount > 0)
		{
			log_warn("Frame too old: age=%lldms, discarding", llLiveTime);
			iCount--;
			continue;
		}

		if(ic++%20 == 0)
        {      
			log_debug("Received frame: %dx%d", frame.width, frame.height);
        }
            log_info( "frame.width=(%d), frame.height=(%d) ", frame.width, frame.height);

			us = SYSTEM_PROCESS_TIME(
            iScanedLen = zxing_scan_qrcode(frame.width, frame.height, (unsigned char*)(frame.data), cQrInfo, sizeof(cQrInfo));

            );

        log_info( "zbar scan used time = %llums scanedlen=%d ", us / 1000, iScanedLen);
        /// get scanlen of not
        if (iScanedLen > 0)
        {

//			ret = OVD_QRString(info, (unsigned char *)cQrInfo, iScanedLen);
//        	printf("OVD_QRString ret: %d\n",ret);

            /* Parse QR code data */
            ret =nebula_parser_wifi_info(cQrInfo,info);
			enScanState = QR_OK;
			break;

    	}

        system_sleep_ms(100);
    }

    /* Deinit YUV Scan Stream */
    g_multimedia->camera->stream_unreg_client(streamer);
	if(ret != 0)
	{
		enScanState = QR_TIME_OUT;
		system_sleep_ms(500);
	}
    
	return ret;
}


int nebula_scan_connect_run(void *arg)
{
    nebula_play_file ("WaitForConnecting.wav");

	int ret = -1;
	wifi_info_t stWifiInfo;

    /* TODO: Set YUV channel frame rate during pairing - use multimedia service API */
	while(eLinkState != LINK_STATE_QUIT)
	{
		if(eLinkState == LINK_STATE_RESET)
		{
			eLinkState = LINK_STATE_QR_OR_WAV_INFO_GETTING;
			memset(&stWifiInfo, 0x00, sizeof(stWifiInfo));
            
			ret = qr_scan(&stWifiInfo);
			if (ret == 0) 
			{
				eLinkState = LINK_STATE_RECV_QR_OR_WAV_INFO;
				ret = scan_finished_handle(&stWifiInfo);
				if(ret == 0)
				{
					ret = pair_net_work_process();
				}

				if(ret != 0) /* Pairing failed, re-enter reset mode */
				{
                    if (g_network && g_network->wifi && g_network->wifi->station) {
                        g_network->wifi->station->disconnect();
                    }
                    eLinkState = LINK_STATE_RESET;
				}
				else /* Pairing succeeded */
				{
                    break;
				}
			}
			else
			{
				eLinkState = LINK_STATE_RESET;
			}
		}

		system_sleep_ms(1000);
	}
	return 0;
}


/* New input_manager callback function */
static int button_push_cb(const input_event_t *ev, void *user)
{
    (void)user;
    
    if (ev->device != INPUT_DEVICE_KEYPAD) {
        return 0;
    }
    
    /* Calculate button press duration (need to maintain state) */
    static uint64_t press_start_time = 0;
    uint64_t press_duration = 0;
    
    if (ev->action == INPUT_ACTION_DOWN) {
        press_start_time = ev->timestamp_ms;
        log_debug("Button pressed: code=%d", ev->linux_code);
    } else if (ev->action == INPUT_ACTION_UP) {
        if (press_start_time > 0) {
            press_duration = ev->timestamp_ms - press_start_time;
            log_debug("Button released: duration=%llums", (unsigned long long)press_duration);
            
            /* Long press 1-5 seconds: pair handling */
            if (press_duration >= 1000 && press_duration < 5000) {
                log_info("Pair mode triggered: duration=%llums", (unsigned long long)press_duration);
                nebula_play_file("WaitForConnecting.wav");
            }
            /* Long press 5+ seconds: factory reset */
            else if (press_duration >= 5000) {
                log_info("Factory reset triggered");
            }
            
            press_start_time = 0;
        }
    } else if (ev->action == INPUT_ACTION_LONGPRESS) {
        /* Long press event (detected by framework layer) */
        log_info("Long press detected");
    }
    
    return 0;
}


int nebula_link_init(void)
{
    multimedia_open(&g_multimedia);
    /* Initialize WiFi via network service */
    if (network_open(&g_network) == NETWORK_OK && g_network) {
        if (g_network->wifi) {
            g_network->wifi->init();
            if (g_network->wifi->station) {
                g_network->wifi->station->init();
            }
        }
    }
    
    /* Initialize input via notification service */
    if (notification_open(&g_notification) == NOTIFICATION_OK && g_notification) {
        if (g_notification->input) {
            g_notification->input->init();
            /* Subscribe to button events (keymask=0 means all keys) */
            g_notification->input->subscribe(0, 0, button_push_cb, NULL);
        }
    }

	return NEBULA_PROTOCOL_OK;
}

int nebula_link_deinit(void)
{
    THREAD_RUN_STOP(pair_th);
    /* Unsubscribe and deinitialize input via notification service */
    if (g_notification && g_notification->input) {
        g_notification->input->unsubscribe(button_push_cb, NULL);
        g_notification->input->deinit();
    }
    /* Close notification service */
    if (g_notification) {
        notification_close(g_notification);
        g_notification = NULL;
    }
    /* Close network service */
    if (g_network) {
        network_close(g_network);
        g_network = NULL;
    }
	return NEBULA_PROTOCOL_OK;
}

/* ============================================================================
 * Nebula Pair Wrapper Functions (ops pattern interface)
 * ============================================================================ */

int nebula_pair_init(void)
{
    return nebula_link_init();
}

int nebula_pair_deinit(void)
{
    return nebula_link_deinit();
}

int nebula_pair_scan_connect_run(void *arg)
{
    (void)arg;
    return nebula_scan_connect_run(arg);
}

int nebula_pair_play_file(const char *name)
{
    if (name == NULL) {
        return NEBULA_PROTOCOL_ERROR_INVALID_PARAM;
    }
    return nebula_play_file(name);
}