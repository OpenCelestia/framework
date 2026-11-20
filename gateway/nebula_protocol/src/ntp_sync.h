#ifndef _NTP_SYNC_H_
#define _NTP_SYNC_H_

#include <stdbool.h>

int sync_ntp(char* server);
bool network_connected();
void set_network_connected(bool sta);

/**
 * @brief Background NTP sync thread entry (pthread).
 *
 * Boot: wait up to 60s for wlan0 (no-WiFi products exit after timeout).
 * Sync is triggered by WIFI_EVENT_NETWORK_CONNECTED / wlan0 IP ready, not by busy polling.
 * After success, re-sync at most once per hour; on failure retry after 5s.
 */
void *ntp_background_sync_thread(void *arg);

#endif
