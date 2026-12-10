/*
 * Saved Wi-Fi networks: every SSID the deck has joined, with its password,
 * kept in NVS as one blob. Plain C on deck_hal only (no LVGL, no ESP-IDF),
 * so the simulator's unit test (sim/net_store_test.c) runs this same code.
 *
 * The blob is read and written whole on every call: the list is small and
 * NVS reads are cheap, so there is no cache to fall out of step with it.
 * Call from the LVGL task only (Settings and net_connect both run there).
 *
 * Migration: before this list existed the deck kept one network in the
 * "wifi_ssid" / "wifi_pass" keys. Those stay as the active network (boot
 * joins it). On the first load with no blob yet, that network is seeded as
 * the first entry.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "deck_hal.h"
#include "deck_net.h"

#define SAVED_KEY     "wifi_saved"
#define SAVED_MAGIC   0x44574946u /* "FIWD" little-endian: a deck Wi-Fi list */
#define SAVED_VERSION 1

typedef struct {
    uint32_t    magic;
    uint16_t    version;
    uint16_t    count;
    net_saved_t entry[NET_SAVED_MAX];
} saved_blob_t;

static bool valid_ssid(const char *s) { return s && s[0] && strlen(s) <= NET_SSID_MAX; }
static bool valid_pass(const char *p) { return p && strlen(p) <= NET_PASS_MAX; }

static int index_of(const saved_blob_t *b, const char *ssid)
{
    for (uint16_t i = 0; i < b->count; i++) {
        if (strcmp(b->entry[i].ssid, ssid) == 0) return (int)i;
    }
    return -1;
}

static bool save(const saved_blob_t *b) { return hal_cfg_set_blob(SAVED_KEY, b, sizeof(*b)); }

/* Fills `b` from NVS. A missing or unreadable blob reads as an empty list
 * (an unreadable one is overwritten by the next save). */
static void load(saved_blob_t *b)
{
    memset(b, 0, sizeof(*b));
    size_t len = 0;
    if (!hal_cfg_get_blob(SAVED_KEY, NULL, &len)) {
        /* No list yet: seed it from the network the deck was using. */
        char ssid[NET_SSID_MAX + 1] = "", pass[NET_PASS_MAX + 2] = "";
        hal_cfg_get_str("wifi_ssid", ssid, sizeof(ssid));
        hal_cfg_get_str("wifi_pass", pass, sizeof(pass));
        if (valid_ssid(ssid) && valid_pass(pass)) {
            b->magic   = SAVED_MAGIC;
            b->version = SAVED_VERSION;
            b->count   = 1;
            snprintf(b->entry[0].ssid, sizeof(b->entry[0].ssid), "%s", ssid);
            snprintf(b->entry[0].pass, sizeof(b->entry[0].pass), "%s", pass);
            save(b);
        }
        return;
    }
    size_t want = sizeof(*b);
    if (len != want || !hal_cfg_get_blob(SAVED_KEY, b, &want) || b->magic != SAVED_MAGIC ||
        b->version != SAVED_VERSION || b->count > NET_SAVED_MAX) {
        memset(b, 0, sizeof(*b));
    }
}

size_t net_saved_list(net_saved_t *out, size_t max)
{
    saved_blob_t b;
    load(&b);
    size_t n = b.count < max ? b.count : max;
    if (n) memcpy(out, b.entry, n * sizeof(net_saved_t));
    return n;
}

bool net_saved_find(const char *ssid, char *pass, size_t pass_len)
{
    if (!valid_ssid(ssid)) return false;
    saved_blob_t b;
    load(&b);
    int i = index_of(&b, ssid);
    if (i < 0) return false;
    if (pass && pass_len) snprintf(pass, pass_len, "%s", b.entry[i].pass);
    return true;
}

bool net_saved_upsert(const char *ssid, const char *pass)
{
    if (!valid_ssid(ssid) || !valid_pass(pass)) return false;
    saved_blob_t b;
    load(&b);
    int i = index_of(&b, ssid);
    if (i < 0) {
        if (b.count >= NET_SAVED_MAX) return false;
        i = b.count++;
        memset(b.entry[i].ssid, 0, sizeof(b.entry[i].ssid));
        snprintf(b.entry[i].ssid, sizeof(b.entry[i].ssid), "%s", ssid);
    }
    memset(b.entry[i].pass, 0, sizeof(b.entry[i].pass));
    snprintf(b.entry[i].pass, sizeof(b.entry[i].pass), "%s", pass);
    b.magic   = SAVED_MAGIC;
    b.version = SAVED_VERSION;
    return save(&b);
}

bool net_saved_update(const char *old_ssid, const char *new_ssid, const char *pass)
{
    if (!valid_ssid(old_ssid) || !valid_ssid(new_ssid) || !valid_pass(pass)) return false;
    saved_blob_t b;
    load(&b);
    int i = index_of(&b, old_ssid);
    if (i < 0) return false;
    if (strcmp(old_ssid, new_ssid) != 0 && index_of(&b, new_ssid) >= 0) return false;
    memset(b.entry[i].ssid, 0, sizeof(b.entry[i].ssid));
    snprintf(b.entry[i].ssid, sizeof(b.entry[i].ssid), "%s", new_ssid);
    memset(b.entry[i].pass, 0, sizeof(b.entry[i].pass));
    snprintf(b.entry[i].pass, sizeof(b.entry[i].pass), "%s", pass);
    return save(&b);
}

bool net_saved_remove(const char *ssid)
{
    if (!valid_ssid(ssid)) return false;
    saved_blob_t b;
    load(&b);
    int i = index_of(&b, ssid);
    if (i < 0) return false;
    memmove(&b.entry[i], &b.entry[i + 1], (size_t)(b.count - i - 1) * sizeof(net_saved_t));
    b.count--;
    memset(&b.entry[b.count], 0, sizeof(net_saved_t));
    b.magic   = SAVED_MAGIC;
    b.version = SAVED_VERSION;
    return save(&b);
}
