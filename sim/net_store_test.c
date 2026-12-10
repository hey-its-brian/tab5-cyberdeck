/* The saved Wi-Fi list (components/deck_net/net_store.c) against a RAM
 * stand-in for NVS: migration from the single legacy network, add, replace,
 * rename, remove, the list limit and bad input. */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "deck_net.h"

static int s_fail;
#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #cond);         \
            s_fail++;                                                     \
        }                                                                 \
    } while (0)

/* ---- NVS stand-in (the same contract as deck_hal's settings calls) ------- */

#define SLOTS 8
static struct {
    char key[16];
    char str[96];
    unsigned char blob[2048];
    size_t blob_len;
    bool has_str, has_blob;
} s_kv[SLOTS];

static int slot(const char *key, bool create)
{
    int free_i = -1;
    for (int i = 0; i < SLOTS; i++) {
        if (s_kv[i].key[0] && strcmp(s_kv[i].key, key) == 0) return i;
        if (!s_kv[i].key[0] && free_i < 0) free_i = i;
    }
    if (!create || free_i < 0) return -1;
    snprintf(s_kv[free_i].key, sizeof(s_kv[free_i].key), "%s", key);
    return free_i;
}

bool hal_cfg_get_str(const char *key, char *out, size_t n)
{
    if (n) out[0] = '\0';
    int i = slot(key, false);
    if (i < 0 || !s_kv[i].has_str || n == 0) return false;
    snprintf(out, n, "%s", s_kv[i].str);
    return true;
}

void hal_cfg_set_str(const char *key, const char *value)
{
    int i = slot(key, value != NULL);
    if (i < 0) return;
    if (value) {
        snprintf(s_kv[i].str, sizeof(s_kv[i].str), "%s", value);
        s_kv[i].has_str = true;
    } else {
        s_kv[i].has_str = false;
    }
}

bool hal_cfg_get_blob(const char *key, void *out, size_t *len)
{
    int i = slot(key, false);
    if (i < 0 || !s_kv[i].has_blob) return false;
    if (out) {
        if (*len < s_kv[i].blob_len) return false;
        memcpy(out, s_kv[i].blob, s_kv[i].blob_len);
    }
    *len = s_kv[i].blob_len;
    return true;
}

static bool s_fail_blob_write;

bool hal_cfg_set_blob(const char *key, const void *data, size_t len)
{
    if (s_fail_blob_write) return false;
    int i = slot(key, data != NULL);
    if (i < 0) return false;
    if (data) {
        if (len > sizeof(s_kv[i].blob)) return false;
        memcpy(s_kv[i].blob, data, len);
        s_kv[i].blob_len = len;
        s_kv[i].has_blob = true;
    } else {
        s_kv[i].has_blob = false;
    }
    return true;
}

static void nvs_reset(void)
{
    memset(s_kv, 0, sizeof(s_kv));
    s_fail_blob_write = false;
}

static void set_legacy(const char *ssid, const char *pass)
{
    hal_cfg_set_str("wifi_ssid", ssid);
    hal_cfg_set_str("wifi_pass", pass);
}

static size_t count(void)
{
    net_saved_t tmp[NET_SAVED_MAX + 1];
    return net_saved_list(tmp, NET_SAVED_MAX + 1);
}

int main(void)
{
    net_saved_t list[NET_SAVED_MAX + 1];
    char pass[NET_PASS_MAX + 2];

    /* empty_by_default: no legacy network, no list */
    nvs_reset();
    CHECK(count() == 0);
    CHECK(!net_saved_find("NIGHTCITY-5G", pass, sizeof(pass)));

    /* migrates_legacy_network: the one network the deck was using becomes the first entry */
    nvs_reset();
    set_legacy("NIGHTCITY-5G", "chrome-kiss-77");
    CHECK(count() == 1);
    CHECK(net_saved_list(list, 1) == 1 && strcmp(list[0].ssid, "NIGHTCITY-5G") == 0 &&
          strcmp(list[0].pass, "chrome-kiss-77") == 0);

    /* migration_runs_once: after the list exists, the legacy keys no longer seed it */
    nvs_reset();
    set_legacy("Afterlife", "abcdefgh");
    CHECK(net_saved_upsert("Home", "homepass1"));
    CHECK(net_saved_remove("Afterlife"));
    set_legacy("Afterlife", "abcdefgh"); /* legacy key comes back, the list must not */
    CHECK(count() == 1 && !net_saved_find("Afterlife", NULL, 0) && net_saved_find("Home", NULL, 0));

    /* upsert_adds_in_order */
    nvs_reset();
    CHECK(net_saved_upsert("ARASAKA-GUEST", ""));  /* open network: empty password */
    CHECK(net_saved_upsert("Afterlife", "neon-rain-1"));
    CHECK(net_saved_upsert("NIGHTCITY-5G", "chrome-kiss-77"));
    CHECK(net_saved_list(list, NET_SAVED_MAX) == 3);
    CHECK(strcmp(list[0].ssid, "ARASAKA-GUEST") == 0 && list[0].pass[0] == '\0');
    CHECK(strcmp(list[1].ssid, "Afterlife") == 0 && strcmp(list[2].ssid, "NIGHTCITY-5G") == 0);

    /* upsert_existing_replaces_password_not_entry */
    CHECK(net_saved_upsert("Afterlife", "new-pass-22"));
    CHECK(count() == 3);
    CHECK(net_saved_find("Afterlife", pass, sizeof(pass)) && strcmp(pass, "new-pass-22") == 0);

    /* find_is_case_sensitive */
    CHECK(!net_saved_find("afterlife", NULL, 0));

    /* update_renames_and_sets_password */
    CHECK(net_saved_update("Afterlife", "Afterlife-2G", "pw-for-2g!"));
    CHECK(!net_saved_find("Afterlife", NULL, 0));
    CHECK(net_saved_find("Afterlife-2G", pass, sizeof(pass)) && strcmp(pass, "pw-for-2g!") == 0);
    CHECK(net_saved_list(list, NET_SAVED_MAX) == 3 && strcmp(list[1].ssid, "Afterlife-2G") == 0); /* same slot */

    /* update_same_name_changes_only_password */
    CHECK(net_saved_update("Afterlife-2G", "Afterlife-2G", "pw-3"));
    CHECK(net_saved_find("Afterlife-2G", pass, sizeof(pass)) && strcmp(pass, "pw-3") == 0);

    /* update_refuses_missing_or_clashing_names */
    CHECK(!net_saved_update("Nope", "Other", "x"));
    CHECK(!net_saved_update("Afterlife-2G", "NIGHTCITY-5G", "x")); /* would duplicate */
    CHECK(net_saved_find("Afterlife-2G", pass, sizeof(pass)) && strcmp(pass, "pw-3") == 0); /* untouched */

    /* remove_keeps_the_rest_in_order */
    CHECK(net_saved_remove("Afterlife-2G"));
    CHECK(!net_saved_remove("Afterlife-2G"));
    CHECK(net_saved_list(list, NET_SAVED_MAX) == 2);
    CHECK(strcmp(list[0].ssid, "ARASAKA-GUEST") == 0 && strcmp(list[1].ssid, "NIGHTCITY-5G") == 0);
    CHECK(net_saved_find("NIGHTCITY-5G", pass, sizeof(pass)) && strcmp(pass, "chrome-kiss-77") == 0);

    /* remove_all_stays_empty_and_does_not_reseed_from_legacy */
    CHECK(net_saved_remove("ARASAKA-GUEST"));
    CHECK(net_saved_remove("NIGHTCITY-5G"));
    CHECK(count() == 0);
    set_legacy("NIGHTCITY-5G", "chrome-kiss-77");
    CHECK(count() == 0);

    /* limit: NET_SAVED_MAX entries fit, one more is refused and the list is unchanged */
    nvs_reset();
    char ssid[NET_SSID_MAX + 1];
    for (int i = 0; i < NET_SAVED_MAX; i++) {
        snprintf(ssid, sizeof(ssid), "net-%02d", i);
        CHECK(net_saved_upsert(ssid, "password1"));
    }
    CHECK(!net_saved_upsert("one-too-many", "password1"));
    CHECK(count() == NET_SAVED_MAX && !net_saved_find("one-too-many", NULL, 0));
    CHECK(net_saved_upsert("net-03", "replaced1")); /* replacing still works when full */
    CHECK(net_saved_find("net-03", pass, sizeof(pass)) && strcmp(pass, "replaced1") == 0);

    /* bad_input_is_refused */
    nvs_reset();
    char long_ssid[NET_SSID_MAX + 2];
    memset(long_ssid, 'x', sizeof(long_ssid) - 1);
    long_ssid[sizeof(long_ssid) - 1] = '\0';
    char long_pass[NET_PASS_MAX + 2];
    memset(long_pass, 'p', sizeof(long_pass) - 1);
    long_pass[sizeof(long_pass) - 1] = '\0';
    CHECK(!net_saved_upsert("", "pw"));
    CHECK(!net_saved_upsert(long_ssid, "pw"));
    CHECK(!net_saved_upsert("Net", long_pass));
    CHECK(!net_saved_upsert(NULL, "pw"));
    CHECK(!net_saved_upsert("Net", NULL));
    CHECK(count() == 0);
    CHECK(net_saved_upsert("Net", "")); /* open network is fine */
    CHECK(!net_saved_update("Net", "", "x"));
    CHECK(!net_saved_find("", NULL, 0));

    /* a 32-character SSID and a 63-character passphrase are the limits */
    char max_ssid[NET_SSID_MAX + 1], max_pass[NET_PASS_MAX + 1];
    memset(max_ssid, 's', NET_SSID_MAX);
    max_ssid[NET_SSID_MAX] = '\0';
    memset(max_pass, 'p', NET_PASS_MAX);
    max_pass[NET_PASS_MAX] = '\0';
    CHECK(net_saved_upsert(max_ssid, max_pass));
    CHECK(net_saved_find(max_ssid, pass, sizeof(pass)) && strlen(pass) == NET_PASS_MAX);

    /* unreadable_blob_reads_as_empty: garbage under the key is not trusted */
    nvs_reset();
    CHECK(net_saved_upsert("Home", "homepass1"));
    unsigned char junk[sizeof(net_saved_t) * 2];
    memset(junk, 0xA5, sizeof(junk));
    hal_cfg_set_blob("wifi_saved", junk, sizeof(junk));
    CHECK(count() == 0);
    CHECK(net_saved_upsert("Fresh", "freshpass"));  /* and the next save makes it valid again */
    CHECK(count() == 1 && net_saved_find("Fresh", NULL, 0));

    /* write_failure_propagates: NVS rejection fails upsert, update, remove */
    s_fail_blob_write = true;
    CHECK(!net_saved_upsert("Another", "pw"));
    CHECK(!net_saved_update("Fresh", "Fresh", "newpw"));
    CHECK(!net_saved_remove("Fresh"));
    s_fail_blob_write = false;
    CHECK(count() == 1 && net_saved_find("Fresh", pass, sizeof(pass)) && strcmp(pass, "freshpass") == 0);

    /* old_password_bytes_cleared: shorter/empty replacement leaves no tail in the blob */
    CHECK(net_saved_upsert("Fresh", "super-secret-long-password"));
    CHECK(net_saved_upsert("Fresh", "ok"));
    CHECK(net_saved_list(list, 1) == 1);
    for (size_t k = 3; k < sizeof(list[0].pass); k++) CHECK(list[0].pass[k] == '\0');
    CHECK(net_saved_update("Fresh", "Fresh", "another-secret-long-password"));
    CHECK(net_saved_update("Fresh", "Fresh", ""));
    CHECK(net_saved_list(list, 1) == 1);
    for (size_t k = 0; k < sizeof(list[0].pass); k++) CHECK(list[0].pass[k] == '\0');

    printf("%s (%d failures)\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
