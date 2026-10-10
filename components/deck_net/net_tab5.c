/*
 * Wi-Fi on the Tab5: the radio is an ESP32-C6 running M5Stack's ESP-Hosted
 * slave firmware, reached over SDIO. esp_wifi_remote makes the usual
 * esp_wifi_* API work across that link, so this reads like ordinary
 * ESP-IDF station code. The first esp_wifi_init() resets the C6 and waits
 * for it, which can take a few seconds, so everything runs on a task.
 */
#include "deck_net.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "deck_hal.h"
#include "lvgl.h"
#include "esp_crt_bundle.h"
#include "esp_event.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "lwip/etharp.h"
#include "lwip/netif.h"
#include "mdns.h"
#include "net_tools.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "net";

#define SCAN_MAX 24
#define HTTP_MAX (1024 * 1024) /* large replies land in PSRAM (malloc above 4 KB does) */

static volatile net_state_t s_state = NET_STARTING;
static esp_netif_t *s_sta;
static char s_ssid[33];
static char s_ip[16];
static int s_fails;
static esp_timer_handle_t s_retry;
static volatile bool s_ready;
static volatile bool s_synced;
static bool s_sntp_started;

/* Gateway state. The AP netif always exists; the radio only runs it in
 * APSTA mode while the gateway is on. */
#define GW_MAX_CLIENTS 4
static esp_netif_t *s_ap;
static bool s_gw_on;
static bool s_gw_nat;
static char s_gw_ssid[33];
static char s_gw_pass[65];
static char s_gw_ip[16];
static volatile int s_gw_clients;
static int s_gw_third = 73; /* AP is 192.168.<third>.1/24 */

static net_ap_t s_scan[SCAN_MAX];
static size_t s_scan_n;
#define BSS_MAX 48
static net_bss_t s_bss[BSS_MAX];
static size_t s_bss_n;

static const char *auth_name(wifi_auth_mode_t m)
{
    switch (m) {
        case WIFI_AUTH_OPEN: return "OPEN";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA";
        case WIFI_AUTH_WPA2_PSK: return "WPA2";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/2";
        case WIFI_AUTH_WPA3_PSK: return "WPA3";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/3";
        case WIFI_AUTH_WPA2_ENTERPRISE: return "ENT";
        default: return "OTHER";
    }
}
static volatile bool s_scan_done = true;

/* ---- Clock --------------------------------------------------------------- */

static void time_synced(struct timeval *tv)
{
    (void)tv;
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    hal_rtc_set(&local); /* keep the RTC right for boots without Wi-Fi */
    s_synced = true;
    ESP_LOGI(TAG, "clock synced: %04d-%02d-%02d %02d:%02d:%02d", local.tm_year + 1900, local.tm_mon + 1,
             local.tm_mday, local.tm_hour, local.tm_min, local.tm_sec);
}

static void sntp_start(void)
{
    if (s_sntp_started) {
        esp_sntp_restart();
        return;
    }
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2, ESP_SNTP_SERVER_LIST("pool.ntp.org", "time.google.com"));
    cfg.sync_cb           = time_synced;
    if (esp_netif_sntp_init(&cfg) == ESP_OK) s_sntp_started = true;
}


static void gw_uplink_up(const esp_netif_ip_info_t *sta);

/* Internal DMA-capable RAM is what the SDIO link to the C6 needs; the driver
 * aborts when it runs dry. Debug-level log while clients are on the AP. */
static void gw_stats_cb(void *arg)
{
    (void)arg;
    if (s_gw_clients <= 0) return;
    uint32_t caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;
    ESP_LOGD(TAG, "heap: internal free %u, largest %u, low-water %u; dma largest %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(caps));
}

/* ---- Gateway ------------------------------------------------------------- */

static const uint8_t k_gw_thirds[] = {73, 74, 99, 137, 201};

static void gw_set_subnet(int third)
{
    esp_netif_ip_info_t ip = {0};
    esp_netif_set_ip4_addr(&ip.ip, 192, 168, third, 1);
    esp_netif_set_ip4_addr(&ip.gw, 192, 168, third, 1);
    esp_netif_set_ip4_addr(&ip.netmask, 255, 255, 255, 0);
    esp_netif_dhcps_stop(s_ap); /* "already stopped" is fine */
    esp_netif_set_ip_info(s_ap, &ip);
    s_gw_third = third;
    snprintf(s_gw_ip, sizeof(s_gw_ip), IPSTR, IP2STR(&ip.ip));
}

static void gw_load(void)
{
    s_gw_on = hal_cfg_get_i32("gw_on", 0) != 0;
    hal_cfg_get_str("gw_ssid", s_gw_ssid, sizeof(s_gw_ssid));
    hal_cfg_get_str("gw_pass", s_gw_pass, sizeof(s_gw_pass));
    if (s_gw_ssid[0] && strlen(s_gw_pass) >= 8) return;

    uint8_t mac[6] = {0};
    esp_wifi_get_mac(WIFI_IF_AP, mac);
    snprintf(s_gw_ssid, sizeof(s_gw_ssid), "deck-%02X%02X", mac[4], mac[5]);
    static const char cs[] = "abcdefghjkmnpqrstuvwxyz23456789"; /* no look-alikes */
    for (int i = 0; i < 10; i++) s_gw_pass[i] = cs[esp_random() % (sizeof(cs) - 1)];
    s_gw_pass[10] = '\0';
    hal_cfg_set_str("gw_ssid", s_gw_ssid);
    hal_cfg_set_str("gw_pass", s_gw_pass);
}

/* Bring the AP up or down. Called with the radio ready. */
static void gw_apply(void)
{
    if (!s_gw_on) {
        esp_netif_napt_disable(s_ap);
        s_gw_nat   = false;
        s_gw_ip[0] = '\0';
        s_gw_clients = 0;
        esp_wifi_set_mode(WIFI_MODE_STA);
        esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        return;
    }
    wifi_config_t ap = {0};
    strlcpy((char *)ap.ap.ssid, s_gw_ssid, sizeof(ap.ap.ssid));
    strlcpy((char *)ap.ap.password, s_gw_pass, sizeof(ap.ap.password));
    ap.ap.ssid_len       = strlen(s_gw_ssid);
    ap.ap.authmode       = WIFI_AUTH_WPA2_PSK;
    ap.ap.max_connection = GW_MAX_CLIENTS;
    ap.ap.pmf_cfg.required = false;
    gw_set_subnet(s_gw_third);
    esp_wifi_set_mode(WIFI_MODE_APSTA);
    esp_wifi_set_config(WIFI_IF_AP, &ap);
    esp_wifi_set_ps(WIFI_PS_NONE); /* latency over battery while sharing */
    if (s_state == NET_CONNECTED) {
        esp_netif_ip_info_t sta;
        if (esp_netif_get_ip_info(s_sta, &sta) == ESP_OK) gw_uplink_up(&sta);
    }
}

/* The uplink has an address: move the AP off its subnet if they collide,
 * hand clients the uplink's DNS, and turn the router on. */
static void gw_uplink_up(const esp_netif_ip_info_t *sta)
{
    if (!s_gw_on || !s_ap) return;

    uint32_t mask = sta->netmask.addr;
    bool clear = false;
    for (size_t i = 0; i < sizeof(k_gw_thirds); i++) {
        esp_netif_ip_info_t ap;
        if (esp_netif_get_ip_info(s_ap, &ap) != ESP_OK) break;
        if ((sta->ip.addr & mask) != (ap.ip.addr & mask)) { clear = true; break; }
        ESP_LOGW(TAG, "uplink %s overlaps the AP subnet, moving the AP", s_ssid);
        gw_set_subnet(k_gw_thirds[(i + 1) % sizeof(k_gw_thirds)]);
        esp_wifi_deauth_sta(0); /* clients rejoin and take a new lease */
    }
    if (!clear) {
        /* Every candidate third collides with the uplink's netmask (it covers
         * all of 192.168.0.0/16): leave DHCP/NAT off rather than route onto a
         * subnet indistinguishable from the uplink's. */
        ESP_LOGE(TAG, "gateway FAILED: no AP subnet clear of uplink %s, NAT disabled", s_ssid);
        s_gw_nat = false;
        return;
    }

    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_dns_info(s_sta, ESP_NETIF_DNS_MAIN, &dns) != ESP_OK || dns.ip.u_addr.ip4.addr == 0)
        esp_netif_set_ip4_addr(&dns.ip.u_addr.ip4, 1, 1, 1, 1);
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    esp_netif_dhcps_stop(s_ap);
    esp_netif_set_dns_info(s_ap, ESP_NETIF_DNS_MAIN, &dns);
    uint8_t offer = 0x02; /* OFFER_DNS: put our DNS in the lease */
    esp_netif_dhcps_option(s_ap, ESP_NETIF_OP_SET, ESP_NETIF_DOMAIN_NAME_SERVER, &offer, sizeof(offer));
    esp_err_t ds = esp_netif_dhcps_start(s_ap);
    ESP_LOGI(TAG, "AP dhcps start: %s, DNS " IPSTR, esp_err_to_name(ds), IP2STR(&dns.ip.u_addr.ip4));

    esp_netif_set_default_netif(s_sta);
    s_gw_nat = esp_netif_napt_enable(s_ap) == ESP_OK;
    ESP_LOGI(TAG, "gateway %s: AP '%s' %s -> '%s' NAT %s", s_gw_nat ? "up" : "FAILED", s_gw_ssid, s_gw_ip, s_ssid,
             s_gw_nat ? "on" : "off");
}

/* ---- Wi-Fi events -------------------------------------------------------- */

static void retry_cb(void *arg)
{
    (void)arg;
    if (s_state == NET_CONNECTING && s_ssid[0]) esp_wifi_connect();
}

static void on_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (s_ssid[0]) {
            s_state = NET_CONNECTING;
            esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_ip[0] = '\0';
        s_gw_nat = false;
        if (!s_ssid[0]) {
            s_state = NET_IDLE;
            return;
        }
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        s_state                           = NET_CONNECTING;
        s_fails++;
        int delay_s = 1 << (s_fails < 5 ? s_fails : 5); /* 2, 4, 8, 16, 32 */
        if (delay_s > 30) delay_s = 30;
        ESP_LOGW(TAG, "disconnected (reason %d), retry in %ds", ev ? ev->reason : -1, delay_s);
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, (uint64_t)delay_s * 1000000ULL);
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_SCAN_DONE) {
        uint16_t n             = BSS_MAX;
        wifi_ap_record_t *recs = calloc(BSS_MAX, sizeof(*recs));
        s_scan_n               = 0;
        s_bss_n                = 0;
        if (recs && esp_wifi_scan_get_ap_records(&n, recs) == ESP_OK) {
            for (uint16_t i = 0; i < n && s_bss_n < BSS_MAX; i++) {
                net_bss_t *b = &s_bss[s_bss_n++];
                strlcpy(b->ssid, (char *)recs[i].ssid, sizeof(b->ssid));
                memcpy(b->bssid, recs[i].bssid, 6);
                b->channel = recs[i].primary;
                b->rssi    = recs[i].rssi;
                strlcpy(b->auth, auth_name(recs[i].authmode), sizeof(b->auth));
            }
            for (uint16_t i = 0; i < n && s_scan_n < SCAN_MAX; i++) {
                if (recs[i].ssid[0] == '\0') continue;
                bool dup = false; /* mesh networks repeat; records come strongest first */
                for (size_t j = 0; j < s_scan_n && !dup; j++) dup = !strcmp(s_scan[j].ssid, (char *)recs[i].ssid);
                if (dup) continue;
                net_ap_t *ap = &s_scan[s_scan_n++];
                strlcpy(ap->ssid, (char *)recs[i].ssid, sizeof(ap->ssid));
                ap->rssi   = recs[i].rssi;
                ap->secure = recs[i].authmode != WIFI_AUTH_OPEN;
            }
        }
        free(recs);
        ESP_LOGI(TAG, "scan: %d networks%s%s", (int)s_scan_n, s_scan_n ? ", strongest " : "",
                 s_scan_n ? s_scan[0].ssid : "");
        s_scan_done = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_START) {
        ESP_LOGI(TAG, "AP started");
    } else if (base == IP_EVENT && id == IP_EVENT_AP_STAIPASSIGNED) {
        ip_event_ap_staipassigned_t *ev = (ip_event_ap_staipassigned_t *)data;
        ESP_LOGI(TAG, "AP lease: " IPSTR, IP2STR(&ev->ip));
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        wifi_event_ap_staconnected_t *ev = (wifi_event_ap_staconnected_t *)data;
        ESP_LOGI(TAG, "AP client joined " MACSTR, MAC2STR(ev->mac));
        s_gw_clients++;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STADISCONNECTED) {
        wifi_event_ap_stadisconnected_t *ev = (wifi_event_ap_stadisconnected_t *)data;
        ESP_LOGW(TAG, "AP client left " MACSTR " (reason %d)", MAC2STR(ev->mac), ev->reason);
        if (s_gw_clients > 0) s_gw_clients--;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STOP) {
        s_gw_clients = 0;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_state = NET_CONNECTED;
        s_fails = 0;
        ESP_LOGI(TAG, "connected to '%s', IP %s", s_ssid, s_ip);
        sntp_start();
        gw_uplink_up(&ev->ip_info);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        s_gw_nat = false;
    }
}

static void apply_config(const char *ssid, const char *pass)
{
    wifi_config_t sta = {0};
    strlcpy((char *)sta.sta.ssid, ssid, sizeof(sta.sta.ssid));
    strlcpy((char *)sta.sta.password, pass, sizeof(sta.sta.password));
    sta.sta.threshold.authmode = pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    sta.sta.sae_pwe_h2e        = WPA3_SAE_PWE_BOTH;
    sta.sta.pmf_cfg.capable    = true;
    esp_wifi_set_config(WIFI_IF_STA, &sta);
}

/* ---- Startup ------------------------------------------------------------- */

static void net_task(void *arg)
{
    (void)arg;
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err          = esp_wifi_init(&cfg); /* resets the C6 and waits for the SDIO link */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Wi-Fi radio (ESP32-C6) not available: %s", esp_err_to_name(err));
        s_state = NET_NO_RADIO;
        vTaskDelete(NULL);
        return;
    }
    esp_wifi_set_storage(WIFI_STORAGE_RAM); /* credentials live in our own NVS */
    esp_wifi_set_mode(WIFI_MODE_STA);
    gw_load();

    char pass[65] = "";
    hal_cfg_get_str("wifi_ssid", s_ssid, sizeof(s_ssid));
    hal_cfg_get_str("wifi_pass", pass, sizeof(pass));
    if (s_ssid[0]) apply_config(s_ssid, pass);
    s_state = s_ssid[0] ? NET_CONNECTING : NET_IDLE;
    s_ready = true;
    if (s_gw_on) gw_apply(); /* APSTA before start, so the AP comes up with the STA */
    esp_wifi_start(); /* STA_START then connects if configured */
#ifdef DECK_NET_BOOT_SCAN
    net_scan_start(); /* bring-up check: proves the C6 link end to end */
#endif
    vTaskDelete(NULL);
}

/* Some Tab5s (newer batches, seen with an ST7123 panel) deliver STA_START
 * twice through ESP-Hosted. The default handler then starts the netif again
 * and lwIP asserts "netif already added". This handler is registered before
 * the defaults, and the event loop runs handlers in registration order: on a
 * duplicate it takes the netif down first, so the default restart is clean. */
static int s_sta_starts;

static void sta_start_guard(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (id == WIFI_EVENT_STA_STOP) {
        s_sta_starts = 0;
    } else if (id == WIFI_EVENT_STA_START && ++s_sta_starts > 1 && s_sta) {
        ESP_LOGW(TAG, "duplicate STA_START (%d), restarting the netif", s_sta_starts);
        esp_netif_action_stop(s_sta, base, id, data);
    }
}

void net_init(void)
{
    esp_netif_init();
    esp_event_loop_create_default();
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_START, sta_start_guard, NULL);
    esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_STA_STOP, sta_start_guard, NULL);
    s_sta = esp_netif_create_default_wifi_sta();
    esp_netif_set_hostname(s_sta, "deck");
    s_ap = esp_netif_create_default_wifi_ap();

    const esp_timer_create_args_t targs = {.callback = retry_cb, .name = "wifi_retry"};
    esp_timer_create(&targs, &s_retry);
    static esp_timer_handle_t stats;
    const esp_timer_create_args_t sargs = {.callback = gw_stats_cb, .name = "gw_stats"};
    esp_timer_create(&sargs, &stats);
    esp_timer_start_periodic(stats, 2000000);
    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, on_event, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_AP_STAIPASSIGNED, on_event, NULL);

    xTaskCreatePinnedToCore(net_task, "net", 6144, NULL, 5, NULL, 0);
}

/* ---- Queries and control ------------------------------------------------- */

net_state_t net_state(void) { return s_state; }

const char *net_state_name(net_state_t s)
{
    switch (s) {
        case NET_STARTING: return "STARTING";
        case NET_NO_RADIO: return "NO RADIO";
        case NET_IDLE: return "NOT SET UP";
        case NET_CONNECTING: return "CONNECTING";
        case NET_CONNECTED: return "ONLINE";
    }
    return "?";
}

const char *net_ssid(void) { return s_ssid; }
const char *net_ip(void) { return s_ip; }

int net_rssi(void)
{
    int rssi = 0;
    if (s_state == NET_CONNECTED && esp_wifi_sta_get_rssi(&rssi) == ESP_OK) return rssi;
    return 0;
}

int net_bars(void)
{
    int r = net_rssi();
    if (r == 0) return 0;
    return r > -55 ? 4 : r > -65 ? 3 : r > -75 ? 2 : 1;
}

void net_connect(const char *ssid, const char *pass)
{
    hal_cfg_set_str("wifi_ssid", ssid);
    hal_cfg_set_str("wifi_pass", pass);
    strlcpy(s_ssid, ssid, sizeof(s_ssid));
    if (!s_ready) return; /* net_task applies it once the radio is up */
    s_fails = 0;
    s_state = NET_CONNECTING;
    esp_wifi_disconnect();
    apply_config(ssid, pass);
    esp_wifi_connect();
}

void net_forget(void)
{
    hal_cfg_set_str("wifi_ssid", NULL);
    hal_cfg_set_str("wifi_pass", NULL);
    s_ssid[0] = '\0';
    if (s_ready) {
        esp_timer_stop(s_retry);
        esp_wifi_disconnect();
        s_state = NET_IDLE;
    }
}

bool net_scan_start(void)
{
    if (!s_ready || !s_scan_done) return false;
    s_scan_done = false;
    if (esp_wifi_scan_start(NULL, false) != ESP_OK) {
        s_scan_done = true;
        return false;
    }
    return true;
}

bool net_scan_done(void) { return s_scan_done; }

size_t net_scan_results(net_ap_t *out, size_t max)
{
    size_t n = s_scan_n < max ? s_scan_n : max;
    memcpy(out, s_scan, n * sizeof(net_ap_t));
    return n;
}

size_t net_scan_bss(net_bss_t *out, size_t max)
{
    size_t n = s_bss_n < max ? s_bss_n : max;
    memcpy(out, s_bss, n * sizeof(net_bss_t));
    return n;
}

/* ---- Gateway control ----------------------------------------------------- */

void net_gw_enable(bool on)
{
    s_gw_on = on;
    hal_cfg_set_i32("gw_on", on ? 1 : 0);
    if (s_ready) gw_apply(); /* otherwise net_task applies it after bring-up */
}

bool net_gw_enabled(void) { return s_gw_on; }
const char *net_gw_ssid(void) { return s_gw_ssid; }
const char *net_gw_pass(void) { return s_gw_pass; }
const char *net_gw_ip(void) { return s_gw_on ? s_gw_ip : ""; }
int net_gw_clients(void) { return s_gw_on ? s_gw_clients : 0; }
bool net_gw_nat_active(void) { return s_gw_on && s_gw_nat; }

bool net_gw_set(const char *ssid, const char *pass)
{
    size_t sl = strlen(ssid), pl = strlen(pass);
    if (sl == 0 || sl > 32 || pl < 8 || pl > 63) return false;
    strlcpy(s_gw_ssid, ssid, sizeof(s_gw_ssid));
    strlcpy(s_gw_pass, pass, sizeof(s_gw_pass));
    hal_cfg_set_str("gw_ssid", s_gw_ssid);
    hal_cfg_set_str("gw_pass", s_gw_pass);
    if (s_gw_on && s_ready) gw_apply();
    return true;
}

bool net_time_synced(void) { return s_synced; }

/* ---- LAN discovery hooks ------------------------------------------------- */

bool net_local_ip(uint32_t *ip, uint32_t *mask)
{
    esp_netif_ip_info_t info;
    if (s_sta == NULL || s_state != NET_CONNECTED || esp_netif_get_ip_info(s_sta, &info) != ESP_OK) return false;
    *ip   = ntohl(info.ip.addr);
    *mask = ntohl(info.netmask.addr);
    return *ip != 0;
}

static bool s_mdns_up;

int net_mdns_hosts(net_host_t *out, int max, int timeout_ms)
{
    if (!s_mdns_up) {
        if (mdns_init() != ESP_OK) return 0; /* the portal may have started it already: fine */
        s_mdns_up = true;
    }
    /* The service types a home network tends to carry. */
    static const char *const types[] = {"_http", "_https", "_ssh", "_smb", "_afpovertcp", "_ipp", "_printer",
                                        "_airplay", "_raop", "_googlecast", "_hap", "_spotify-connect", "_workstation",
                                        "_esphomelib", "_matter", "_sonos", "_homekit", "_companion-link"};
    int n            = 0;
    int per          = timeout_ms / (int)(sizeof(types) / sizeof(types[0]));
    if (per < 120) per = 120;
    for (size_t t = 0; t < sizeof(types) / sizeof(types[0]) && n < max; t++) {
        mdns_result_t *res = NULL;
        if (mdns_query_ptr(types[t], "_tcp", (uint32_t)per, 16, &res) != ESP_OK) continue;
        for (mdns_result_t *r = res; r && n < max; r = r->next) {
            for (mdns_ip_addr_t *a = r->addr; a; a = a->next) {
                if (a->addr.type != ESP_IPADDR_TYPE_V4) continue;
                net_host_t *h = &out[n];
                memset(h, 0, sizeof(*h));
                snprintf(h->ip, sizeof(h->ip), IPSTR, IP2STR(&a->addr.u_addr.ip4));
                bool dup = false;
                for (int i = 0; i < n && !dup; i++) dup = strcmp(out[i].ip, h->ip) == 0;
                if (dup) break;
                snprintf(h->name, sizeof(h->name), "%s", r->hostname ? r->hostname : (r->instance_name ? r->instance_name : ""));
                snprintf(h->service, sizeof(h->service), "%s", types[t]);
                n++;
                break;
            }
        }
        mdns_query_results_free(res);
    }
    return n;
}

bool net_arp_mac(const char *ip, uint8_t mac[6])
{
    struct netif *nif = (struct netif *)esp_netif_get_netif_impl(s_sta);
    ip4_addr_t addr;
    if (nif == NULL || !ip4addr_aton(ip, &addr)) return false;
    struct eth_addr *eth = NULL;
    const ip4_addr_t *ipr = NULL;
    if (etharp_find_addr(nif, &addr, &eth, &ipr) < 0 || eth == NULL) return false;
    memcpy(mac, eth->addr, 6);
    return true;
}


/* ---- Async fetch --------------------------------------------------------- */

typedef struct {
    char *url;
    char *body;
    size_t len;
    net_fetch_cb_t cb;
    void *user;
    volatile bool *alive;
} fetch_t;

static void fetch_deliver(void *arg)
{
    fetch_t *f = (fetch_t *)arg;
    if (f->alive == NULL || *f->alive) f->cb(f->body, f->len, f->user);
    free(f->body);
    free(f->url);
    free(f);
}

static void fetch_task(void *arg)
{
    fetch_t *f = (fetch_t *)arg;
    f->body    = net_http_get(f->url, &f->len);
    hal_lvgl_lock(0);
    lv_async_call(fetch_deliver, f); /* lv_async_call is not thread safe: hold the lock */
    hal_lvgl_unlock();
    vTaskDelete(NULL);
}

void net_fetch(const char *url, net_fetch_cb_t cb, void *user, volatile bool *alive)
{
    fetch_t *f = (fetch_t *)calloc(1, sizeof(fetch_t));
    f->url     = strdup(url);
    f->cb      = cb;
    f->user    = user;
    f->alive   = alive;
    /* TLS handshakes need a deep stack. */
    if (xTaskCreatePinnedToCore(fetch_task, "fetch", 10240, f, 4, NULL, 0) != pdPASS) {
        lv_async_call(fetch_deliver, f);
    }
}

/* ---- HTTP ---------------------------------------------------------------- */

static char *read_body(esp_http_client_handle_t c, size_t *len)
{
    size_t cap = 8192, n = 0;
    char *buf  = malloc(cap);
    while (buf) {
        if (n + 1024 >= cap) {
            if (cap >= HTTP_MAX) {
                ESP_LOGW(TAG, "reply over %d KB, dropped", HTTP_MAX / 1024);
                free(buf);
                return NULL; /* a cut-off body is worse than none */
            }
            char *nb = realloc(buf, cap * 2);
            if (nb == NULL) {
                free(buf);
                return NULL;
            }
            buf = nb;
            cap *= 2;
        }
        int r = esp_http_client_read(c, buf + n, (int)(cap - n - 1));
        if (r <= 0) break;
        n += (size_t)r;
    }
    if (buf) buf[n] = '\0';
    if (len) *len = n;
    return buf;
}

/* One client is kept between requests to the same server so the TLS
 * session stays up: a handshake costs about 50 KB of internal RAM and a
 * second or two, and a vault sync makes hundreds of requests in a row. */
static esp_http_client_handle_t s_keep;
static char s_keep_origin[160]; /* scheme://host:port the client was made for */
static char s_keep_user[64];

static bool same_origin(const char *url, char *origin, size_t n)
{
    const char *p = strstr(url, "://");
    if (p == NULL) return false;
    const char *end = strchr(p + 3, '/');
    size_t olen     = end ? (size_t)(end - url) : strlen(url);
    if (olen >= n) return false;
    memcpy(origin, url, olen);
    origin[olen] = '\0';
    return true;
}

void net_http_idle(void)
{
    if (s_keep) {
        esp_http_client_close(s_keep);
        esp_http_client_cleanup(s_keep);
        s_keep = NULL;
    }
    s_keep_origin[0] = '\0';
}

static esp_http_client_handle_t keep_client(const char *url, const char *user, const char *pass)
{
    char origin[160];
    if (!same_origin(url, origin, sizeof(origin))) return NULL;
    if (s_keep && strcmp(origin, s_keep_origin) == 0 && strcmp(user ? user : "", s_keep_user) == 0) {
        esp_http_client_set_url(s_keep, url);
        return s_keep;
    }
    net_http_idle();
    esp_http_client_config_t cfg = {0};
    cfg.url                      = url;
    cfg.timeout_ms               = 20000;
    cfg.crt_bundle_attach        = esp_crt_bundle_attach;
    cfg.buffer_size              = 2048;
    cfg.buffer_size_tx           = 2048;
    cfg.keep_alive_enable        = true;
    if (user && user[0]) {
        cfg.username  = user;
        cfg.password  = pass ? pass : "";
        cfg.auth_type = HTTP_AUTH_TYPE_BASIC;
    }
    s_keep = esp_http_client_init(&cfg);
    if (s_keep) {
        snprintf(s_keep_origin, sizeof(s_keep_origin), "%s", origin);
        snprintf(s_keep_user, sizeof(s_keep_user), "%s", user ? user : "");
    }
    return s_keep;
}

static char *do_request(esp_http_client_handle_t c, const char *method, const char *url, const char *body,
                        size_t body_len, int *status, size_t *len)
{
    esp_http_client_method_t m = HTTP_METHOD_GET;
    if (strcmp(method, "PUT") == 0) m = HTTP_METHOD_PUT;
    else if (strcmp(method, "POST") == 0) m = HTTP_METHOD_POST;
    else if (strcmp(method, "DELETE") == 0) m = HTTP_METHOD_DELETE;
    else if (strcmp(method, "HEAD") == 0) m = HTTP_METHOD_HEAD;
    esp_http_client_set_method(c, m);
    esp_http_client_set_header(c, "Accept", "application/json");
    esp_http_client_set_header(c, "Content-Type", body ? "application/json" : NULL);

    char *buf = NULL;
    if (esp_http_client_open(c, body ? (int)body_len : 0) != ESP_OK) return NULL;
    if (body && body_len && esp_http_client_write(c, body, (int)body_len) != (int)body_len) {
        ESP_LOGW(TAG, "%s %s: short write", method, url);
    } else if (esp_http_client_fetch_headers(c) >= 0) {
        if (status) *status = esp_http_client_get_status_code(c);
        buf = read_body(c, len);
    }
    if (buf == NULL) esp_http_client_close(c); /* the stream is in an unknown state; the next call reconnects */
    return buf;
}

char *net_http_request(const char *method, const char *url, const char *user, const char *pass, const char *body,
                       size_t body_len, int *status, size_t *len)
{
    if (status) *status = 0;
    if (s_state != NET_CONNECTED) return NULL;
    esp_http_client_handle_t c = keep_client(url, user, pass);
    if (c == NULL) return NULL;
    char *buf = do_request(c, method, url, body, body_len, status, len);
    if (buf == NULL && (status == NULL || *status == 0)) {
        /* A kept connection the server dropped: start a fresh one, once. */
        net_http_idle();
        c = keep_client(url, user, pass);
        if (c) buf = do_request(c, method, url, body, body_len, status, len);
    }
    return buf;
}

/* ---- Throughput ---------------------------------------------------------- */

static double wall_ms(void) { return (double)esp_timer_get_time() / 1000.0; }

bool net_speed_download(const char *url, size_t max_bytes, int timeout_ms, size_t *bytes, float *ms)
{
    *bytes = 0;
    *ms    = 0;
    if (s_state != NET_CONNECTED) return false;
    esp_http_client_config_t cfg = {0};
    cfg.url                      = url;
    cfg.timeout_ms               = timeout_ms;
    cfg.crt_bundle_attach        = esp_crt_bundle_attach;
    cfg.buffer_size              = 4096;
    cfg.buffer_size_tx           = 1024;
    esp_http_client_handle_t c   = esp_http_client_init(&cfg);
    if (c == NULL) return false;
    bool ok   = false;
    char *buf = malloc(8192);
    double t0 = wall_ms();
    if (buf && esp_http_client_open(c, 0) == ESP_OK && esp_http_client_fetch_headers(c) >= 0 &&
        esp_http_client_get_status_code(c) == 200) {
        t0 = wall_ms(); /* time the body, not the handshake */
        while (*bytes < max_bytes && wall_ms() - t0 < timeout_ms) {
            int r = esp_http_client_read(c, buf, 8192);
            if (r <= 0) break;
            *bytes += (size_t)r;
        }
        ok = *bytes > 0;
    }
    *ms = (float)(wall_ms() - t0);
    free(buf);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return ok;
}

bool net_speed_upload(const char *url, size_t bytes, int timeout_ms, float *ms)
{
    *ms = 0;
    if (s_state != NET_CONNECTED) return false;
    esp_http_client_config_t cfg = {0};
    cfg.url                      = url;
    cfg.timeout_ms               = timeout_ms;
    cfg.crt_bundle_attach        = esp_crt_bundle_attach;
    cfg.buffer_size              = 1024;
    cfg.buffer_size_tx           = 4096;
    esp_http_client_handle_t c   = esp_http_client_init(&cfg);
    if (c == NULL) return false;
    esp_http_client_set_method(c, HTTP_METHOD_POST);
    esp_http_client_set_header(c, "Content-Type", "application/octet-stream");
    bool ok   = false;
    char *buf = malloc(8192);
    if (buf) memset(buf, 'x', 8192);
    double t0 = wall_ms();
    if (buf && esp_http_client_open(c, (int)bytes) == ESP_OK) {
        size_t sent = 0;
        while (sent < bytes && wall_ms() - t0 < timeout_ms) {
            size_t n = bytes - sent < 8192 ? bytes - sent : 8192;
            int w    = esp_http_client_write(c, buf, (int)n);
            if (w <= 0) break;
            sent += (size_t)w;
        }
        if (sent == bytes) {
            esp_http_client_fetch_headers(c);
            int st = esp_http_client_get_status_code(c);
            ok     = st >= 200 && st < 300;
        }
    }
    *ms = (float)(wall_ms() - t0);
    free(buf);
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return ok;
}

char *net_http_get(const char *url, size_t *len)
{
    if (s_state != NET_CONNECTED) return NULL;
    esp_http_client_config_t cfg = {0};
    cfg.url                      = url;
    cfg.timeout_ms               = 10000;
    cfg.crt_bundle_attach        = esp_crt_bundle_attach;
    cfg.buffer_size              = 2048;
    esp_http_client_handle_t c   = esp_http_client_init(&cfg);
    if (c == NULL) return NULL;

    char *buf = NULL;
    if (esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        int status = esp_http_client_get_status_code(c);
        size_t cap = 8192, n = 0;
        buf        = malloc(cap);
        while (buf && status == 200) {
            if (n + 1024 >= cap) {
                if (cap >= HTTP_MAX) break;
                char *nb = realloc(buf, cap * 2);
                if (nb == NULL) break;
                buf = nb;
                cap *= 2;
            }
            int r = esp_http_client_read(c, buf + n, (int)(cap - n - 1));
            if (r <= 0) break;
            n += (size_t)r;
        }
        if (buf && status == 200 && n > 0) {
            buf[n] = '\0';
            if (len) *len = n;
        } else {
            ESP_LOGW(TAG, "GET %s -> HTTP %d", url, status);
            free(buf);
            buf = NULL;
        }
    }
    esp_http_client_close(c);
    esp_http_client_cleanup(c);
    return buf;
}
