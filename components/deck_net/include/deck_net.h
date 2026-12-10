/*
 * deck_net: Wi-Fi station over the Tab5's ESP32-C6, SNTP clock sync and a
 * small HTTPS GET helper. The simulator has its own implementation
 * (sim/net_sim.c) so the UI can be exercised without a radio.
 *
 * All functions are safe to call from the LVGL task; slow work (bringing up
 * the C6 link, connecting, HTTP) happens on deck_net's own task or the
 * caller's worker task.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_STARTING,     /* bringing up the link to the C6 */
    NET_NO_RADIO,     /* the C6 did not answer */
    NET_IDLE,         /* radio up, no network configured */
    NET_CONNECTING,
    NET_CONNECTED,
} net_state_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
    bool secure;
} net_ap_t;

void net_init(void);

net_state_t net_state(void);
const char *net_state_name(net_state_t s);
const char *net_ssid(void);        /* configured network, "" if none */
const char *net_ip(void);          /* "" until connected */
int         net_rssi(void);        /* dBm, 0 when not connected */
int         net_bars(void);        /* 0..4 */

/* Save credentials and (re)connect. `pass` may be "" for open networks.
 * The network is also remembered in the saved list (net_saved_upsert);
 * returns false if the saved list could not store it (e.g. full or NVS
 * write failed), though the connection still starts. */
bool net_connect(const char *ssid, const char *pass);
void net_forget(void);

/* Saved networks: every SSID the deck has joined, with its password, kept
 * in NVS across boots. net_forget() only stops joining the active network;
 * the saved entry stays. Settings edits this list. Call from the LVGL task. */
#define NET_SAVED_MAX 16
#define NET_SSID_MAX  32 /* 802.11 limit, not counting the NUL */
#define NET_PASS_MAX  63 /* WPA2/3 passphrase limit; "" for open networks */

typedef struct {
    char ssid[NET_SSID_MAX + 1];
    char pass[NET_PASS_MAX + 2];
} net_saved_t;

/* Copies up to `max` entries, in the order they were added. */
size_t net_saved_list(net_saved_t *out, size_t max);
/* Looks up an SSID (case-sensitive, as 802.11 is); copies the password
 * into `pass` when `pass` is not NULL. */
bool   net_saved_find(const char *ssid, char *pass, size_t pass_len);
/* Adds the network, or replaces the password if the SSID is already saved.
 * False when the SSID or password is invalid or the list is full. */
bool   net_saved_upsert(const char *ssid, const char *pass);
/* Renames `old_ssid` to `new_ssid` and sets its password. False when
 * `old_ssid` is not saved or `new_ssid` is already another entry. */
bool   net_saved_update(const char *old_ssid, const char *new_ssid, const char *pass);
/* Drops the entry. False when it was not saved. */
bool   net_saved_remove(const char *ssid);

/* Every access point the last scan heard, one per BSSID (NET TOOLS). */
typedef struct {
    char ssid[33];    /* "" for a hidden network */
    uint8_t bssid[6];
    uint8_t channel;  /* 1..14 on the 2.4 GHz band */
    int8_t rssi;
    char auth[8];     /* OPEN, WEP, WPA, WPA2, WPA3, WPA2/3, ENT */
} net_bss_t;

/* Asynchronous scan; poll net_scan_done(), then read the results: one row
 * per network name for the join list, or every BSSID for the scanner. */
bool   net_scan_start(void);
bool   net_scan_done(void);
size_t net_scan_results(net_ap_t *out, size_t max);
size_t net_scan_bss(net_bss_t *out, size_t max);

/* True once SNTP has set the clock this boot. */
bool net_time_synced(void);

/* Blocking HTTPS/HTTP GET into a malloc'd, NUL-terminated buffer (caller
 * frees). Call from a worker task, never the LVGL task. NULL on failure. */
char *net_http_get(const char *url, size_t *len);

/* Blocking request with a method, optional HTTP basic auth and an optional
 * JSON body (CouchDB and friends). The response body comes back malloc'd and
 * NUL-terminated whatever the status (error replies are useful), with the
 * status in *status. NULL only when the request never got an answer. Worker
 * task only. */
char *net_http_request(const char *method, const char *url, const char *user, const char *pass, const char *body,
                       size_t body_len, int *status, size_t *len);

/* Throughput probes (NET TOOLS > SPEED). Download reads and discards up to
 * `max_bytes` from `url`; upload POSTs `bytes` of filler. Both report the
 * bytes moved and the time taken. Worker task only. */
bool net_speed_download(const char *url, size_t max_bytes, int timeout_ms, size_t *bytes, float *ms);
bool net_speed_upload(const char *url, size_t bytes, int timeout_ms, float *ms);

/* Drop the connection net_http_request keeps open between calls to the same
 * server (call when a run of requests is over). */
void net_http_idle(void);

/* Non-blocking GET for UI code: runs on a worker task and calls `cb` on the
 * LVGL task with the body (NULL on failure). The body is freed after `cb`
 * returns. `alive` lets the caller cancel: if *alive is false by the time
 * the result arrives, `cb` is skipped (e.g. the module was closed). */
typedef void (*net_fetch_cb_t)(char *body, size_t len, void *user);
void net_fetch(const char *url, net_fetch_cb_t cb, void *user, volatile bool *alive);

#ifdef __cplusplus
}
#endif
