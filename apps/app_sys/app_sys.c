/*
 * SYSTEM module, three columns:
 *   DISPLAY   brightness, scanlines, boot POST, accent
 *   NETWORK   Wi-Fi status and setup, timezone, clock (manual or NTP)
 *   SYSTEM    live hardware readout and firmware updates
 */
#include "app_sys.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "deck_fx.h"
#include "deck_hal.h"
#include "deck_icons.h"
#include "deck_modal.h"
#include "deck_saver.h"
#include "deck_update.h"
#include "deck_net.h"
#include "deck_ota.h"
#include "deck_shell.h"
#include "deck_home.h"
#include "deck_theme.h"
#include "deck_widgets.h"
#include "deck_wireless.h"

typedef struct {
    lv_obj_t *bright_val;
    lv_obj_t *clock_val;
    lv_obj_t *info[10];
    lv_obj_t *modal;
    lv_obj_t *roll[5];
    lv_timer_t *timer;

    lv_obj_t *net_state;
    lv_obj_t *net_ssid;
    lv_obj_t *net_ip;
    lv_obj_t *net_signal;
    lv_obj_t *join_btn;
    lv_obj_t *scan_btn;
    const char *scan_btn_label;
    lv_obj_t *tz_val;
    lv_obj_t *ntp;
    lv_timer_t *scan_poll;
    lv_obj_t *ota_status;
    lv_obj_t *ota_btn;
    bool ota_want_install; /* a CHECK the user pressed: offer the install as soon as it finds one */

    /* NETWORKS tab: the saved list, rebuilt after every change to it. */
    lv_obj_t *net_add;                    /* the ADD button: focus goes here after a change */
    lv_obj_t *net_list;                   /* rows go here */
    net_saved_t net_items[NET_SAVED_MAX]; /* copies the row buttons point into */
    int net_count;
    lv_obj_t *net_status[NET_SAVED_MAX]; /* per row, refreshed with the clock */
    char net_target[NET_SSID_MAX + 1];   /* the saved network a modal acts on */
    char net_name[NET_SSID_MAX + 1];     /* EDIT: the new name, while its password is asked */
} sys_ui_t;

static sys_ui_t s_ui;

/* Tabs, left to right. Which one shows, and the app whose switch to focus on
 * APPLICATIONS, are kept outside s_ui so app_sys_open_applications() can set
 * them before start(). stop() resets the tab, so every start (rebuilds
 * included) opens on SETTINGS unless APPLICATIONS was asked for; the rebuilds
 * this module triggers (accent, clock modal) all come from the SETTINGS tab. */
enum { TAB_SETTINGS, TAB_NETWORKS, TAB_APPS, TAB_COUNT };
static deck_app_t s_app;
static int s_tab;
static const deck_app_t *s_focus;
static lv_obj_t *s_tab_btn[TAB_COUNT], *s_pages[TAB_COUNT];

enum { INFO_BOARD, INFO_CHIP, INFO_PSRAM, INFO_SRAM, INFO_UPTIME, INFO_KBD, INFO_SD, INFO_PWR, INFO_FW, INFO_SEC, INFO_COUNT };

static const char *s_info_keys[INFO_COUNT] = {
    "BOARD", "CHIP", "PSRAM", "SRAM", "UPTIME", "KEYBOARD", "STORAGE", "POWER", "FIRMWARE", "SECURITY",
};

/* ---- Layout helpers ------------------------------------------------------ */

static lv_obj_t *column_panel(lv_obj_t *parent, int32_t w)
{
    lv_obj_t *p = deck_panel(parent, DECK_CUT_TL | DECK_CUT_BR, 22);
    lv_obj_set_size(p, w, LV_PCT(100));
    deck_panel_set_tab(p, true);
    lv_obj_set_style_pad_all(p, 26, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(p, 14, 0);
    return p;
}

/* A full-width row with a label on the left; returns the row so the caller
 * can add a control aligned right. */
static lv_obj_t *setting_row(lv_obj_t *parent, const char *icon, const char *name)
{
    lv_obj_t *row = deck_box(parent);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_height(row, 46);
    lv_obj_t *l = deck_icon_text(row, icon, name, g_font.mono_m, g_pal.text);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    return row;
}

/* ---- Display settings ---------------------------------------------------- */

static void bright_changed(lv_event_t *e)
{
    lv_obj_t *s = lv_event_get_target_obj(e);
    int32_t v   = lv_slider_get_value(s);
    if (s_ui.bright_val == NULL) return;
    hal_backlight_set((uint8_t)v);
    lv_label_set_text_fmt(s_ui.bright_val, "%ld%%", (long)v);
    if (lv_event_get_code(e) == LV_EVENT_RELEASED || lv_event_get_code(e) == LV_EVENT_DEFOCUSED) {
        hal_cfg_set_i32("bright", v);
    }
}

static void accent_clicked(lv_event_t *e)
{
    int idx = (int)(intptr_t)lv_event_get_user_data(e);
    if (idx == deck_theme_accent()) return;
    hal_cfg_set_i32("accent", idx);
    deck_theme_set_accent(idx);
    deck_shell_rebuild();
}

static void scan_changed(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    hal_cfg_set_i32("scan", on);
    deck_fx_scanlines(on);
}

static void boot_changed(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    hal_cfg_set_i32("boot", on);
}

static const char *const s_kbd_names[3] = {"OFF", "LOW", "HIGH"};

static void kbd_led_clicked(lv_event_t *e)
{
    int level = ((int)hal_cfg_get_i32("kbd_led", 1) + 1) % 3;
    hal_cfg_set_i32("kbd_led", level);
    lv_obj_t *b = lv_event_get_target_obj(e);
    lv_label_set_text(lv_obj_get_child_by_type(b, 0, &lv_label_class), s_kbd_names[level]);
    deck_shell_apply_kbd_light();
}

static void kbd_theme_changed(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    hal_cfg_set_i32("kbd_theme", on);
    deck_shell_apply_kbd_light();
}

/* Home tile style: GLOW, TWO-TONE, NEON (the launcher reads "tile_style"). */
static const char *const s_style_names[3] = {"GLOW", "TWO-TONE", "NEON"};

static void style_clicked(lv_event_t *e)
{
    int style = ((int)hal_cfg_get_i32("tile_style", 0) + 1) % 3;
    hal_cfg_set_i32("tile_style", style);
    lv_obj_t *b = lv_event_get_target_obj(e);
    lv_label_set_text(lv_obj_get_child_by_type(b, 0, &lv_label_class), s_style_names[style]);
}

static const int s_saver_opts[] = {0, 1, 2, 5, 10, 30};
#define SAVER_OPTS ((int)(sizeof(s_saver_opts) / sizeof(s_saver_opts[0])))

static void saver_label(lv_obj_t *btn, int minutes)
{
    char b[16];
    if (minutes) {
        snprintf(b, sizeof(b), "%d MIN", minutes);
    } else {
        snprintf(b, sizeof(b), "OFF");
    }
    lv_label_set_text(lv_obj_get_child_by_type(btn, 0, &lv_label_class), b);
}

static void saver_clicked(lv_event_t *e)
{
    int cur = deck_saver_timeout(), next = 0;
    for (int i = 0; i < SAVER_OPTS; i++) {
        if (s_saver_opts[i] == cur) next = s_saver_opts[(i + 1) % SAVER_OPTS];
    }
    deck_saver_set_timeout(next);
    saver_label(lv_event_get_target_obj(e), next);
}

static void sleep_clicked(lv_event_t *e)
{
    (void)e;
    deck_shell_sleep();
}

static lv_obj_t *add_switch(lv_obj_t *row, bool on, lv_event_cb_t cb)
{
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 76, 38);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_add_event_cb(sw, cb, LV_EVENT_VALUE_CHANGED, NULL);
    return sw;
}

/* ---- Clock modal --------------------------------------------------------- */

/* The modal took over the focus group, so closing it rebuilds the module,
 * which restores the normal focus order (and deletes the modal). */
static void modal_close(void)
{
    if (s_ui.modal) {
        s_ui.modal = NULL;
        deck_shell_rebuild();
    }
}

static void modal_cancel(lv_event_t *e)
{
    (void)e;
    modal_close();
}

static void modal_set(lv_event_t *e)
{
    (void)e;
    struct tm t = {0};
    t.tm_year   = 2024 + (int)lv_roller_get_selected(s_ui.roll[0]) - 1900;
    t.tm_mon    = (int)lv_roller_get_selected(s_ui.roll[1]);
    t.tm_mday   = 1 + (int)lv_roller_get_selected(s_ui.roll[2]);
    t.tm_hour   = (int)lv_roller_get_selected(s_ui.roll[3]);
    t.tm_min    = (int)lv_roller_get_selected(s_ui.roll[4]);
    t.tm_isdst  = -1;
    hal_rtc_set(&t);
    modal_close();
}

static lv_obj_t *make_roller(lv_obj_t *parent, int first, int count, int width_digits, int selected,
                             const char *caption)
{
    static char opts[31 * 5 + 64 * 3];
    size_t n = 0;
    opts[0]  = '\0';
    for (int i = 0; i < count; i++) {
        n += (size_t)snprintf(opts + n, sizeof(opts) - n, "%s%0*d", i ? "\n" : "", width_digits, first + i);
    }

    lv_obj_t *col = deck_box(parent);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(col, 8, 0);
    deck_label(col, g_font.mono_s, g_pal.dim, caption);

    lv_obj_t *r = lv_roller_create(col);
    lv_roller_set_options(r, opts, LV_ROLLER_MODE_NORMAL);
    lv_roller_set_visible_row_count(r, 3);
    lv_obj_set_width(r, width_digits >= 4 ? 130 : 96);
    lv_obj_set_style_text_font(r, g_font.mono_l, 0);
    lv_obj_set_style_bg_color(r, g_pal.panel, 0);
    lv_obj_set_style_border_color(r, g_pal.line, 0);
    lv_obj_set_style_text_color(r, g_pal.dim, 0);
    lv_obj_set_style_bg_color(r, g_pal.accent, LV_PART_SELECTED);
    lv_obj_set_style_text_color(r, g_pal.bg, LV_PART_SELECTED);
    if (selected >= 0 && selected < count) lv_roller_set_selected(r, (uint32_t)selected, LV_ANIM_OFF);
    return r;
}

static void open_clock_modal(lv_event_t *e)
{
    lv_obj_t *app_root = (lv_obj_t *)lv_event_get_user_data(e);
    if (s_ui.modal) return;

    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    s_ui.modal = lv_obj_create(app_root);
    lv_obj_remove_style_all(s_ui.modal);
    lv_obj_add_flag(s_ui.modal, LV_OBJ_FLAG_IGNORE_LAYOUT | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(s_ui.modal, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_ui.modal, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_ui.modal, LV_OPA_70, 0);

    lv_obj_t *p = deck_panel(s_ui.modal, DECK_CUT_TL | DECK_CUT_BR, 22);
    deck_panel_set_tab(p, true);
    deck_panel_set_outline(p, g_pal.accent);
    lv_obj_set_size(p, 760, LV_SIZE_CONTENT);
    lv_obj_center(p);
    lv_obj_set_style_pad_all(p, 30, 0);
    lv_obj_set_flex_flow(p, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(p, 20, 0);

    deck_section(p, "SET CLOCK");

    /* Rebuild the focus order for the modal only. */
    lv_group_t *g = deck_input_group();
    lv_group_remove_all_objs(g);

    lv_obj_t *row = deck_box(p);
    lv_obj_set_width(row, LV_PCT(100));
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(row, LV_FLEX_ALIGN_SPACE_EVENLY, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
    int year     = tm.tm_year + 1900;
    s_ui.roll[0] = make_roller(row, 2024, 17, 4, year - 2024, "YEAR");
    s_ui.roll[1] = make_roller(row, 1, 12, 2, tm.tm_mon, "MON");
    s_ui.roll[2] = make_roller(row, 1, 31, 2, tm.tm_mday - 1, "DAY");
    s_ui.roll[3] = make_roller(row, 0, 24, 2, tm.tm_hour, "HOUR");
    s_ui.roll[4] = make_roller(row, 0, 60, 2, tm.tm_min, "MIN");

    lv_obj_t *btns = deck_box(p);
    lv_obj_set_width(btns, LV_PCT(100));
    lv_obj_set_flex_flow(btns, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btns, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(btns, 16, 0);
    lv_obj_t *cancel = deck_button(btns, "CANCEL", NULL);
    lv_obj_add_event_cb(cancel, modal_cancel, LV_EVENT_CLICKED, NULL);
    lv_obj_t *set = deck_button(btns, "SET", NULL);
    lv_obj_add_event_cb(set, modal_set, LV_EVENT_CLICKED, NULL);

    lv_group_focus_obj(s_ui.roll[3]);
}

/* ---- Network ------------------------------------------------------------- */

#define SCAN_SHOW 16

static net_ap_t s_aps[SCAN_SHOW];
static int s_ap_count;
static char s_join_ssid[33];

static void rebuild_saved(void);
static void refuse(const char *why);

static void join_connect(const char *ssid, const char *pass)
{
    bool saved = net_connect(ssid, pass);
    rebuild_saved();
    if (!saved) {
        char why[160];
        snprintf(why, sizeof(why),
                 "Connecting to %s, but it was not added to NETWORKS (list full at %d or storage error).",
                 ssid, NET_SAVED_MAX);
        refuse(why);
    }
}

static void password_entered(const char *text, void *ud)
{
    (void)ud;
    if (text) join_connect(s_join_ssid, text);
}

static void open_replace_confirmed(bool yes, void *ud)
{
    (void)ud;
    if (yes) join_connect(s_join_ssid, "");
}

typedef enum { SEC_OPEN, SEC_LOCKED, SEC_UNKNOWN } join_sec_t;

/* Joins s_join_ssid. For a scanned network, a saved credential is only reused
 * when it matches the AP's current security mode; manually entered SSIDs have
 * an unknown security mode, so any saved credential is reused as-is. */
static void join_selected(join_sec_t sec)
{
    char pass[NET_PASS_MAX + 2];
    if (sec == SEC_OPEN) {
        if (net_saved_find(s_join_ssid, pass, sizeof(pass)) && pass[0] != '\0') {
            char msg[160];
            snprintf(msg, sizeof(msg),
                     "%s is open, but a password is saved for it. Join as open and replace the saved password?",
                     s_join_ssid);
            deck_modal_confirm_danger("OPEN NETWORK", msg, "JOIN OPEN", open_replace_confirmed, NULL);
        } else {
            join_connect(s_join_ssid, "");
        }
    } else if (sec == SEC_LOCKED) {
        if (net_saved_find(s_join_ssid, pass, sizeof(pass)) && pass[0] != '\0') {
            join_connect(s_join_ssid, pass);
        } else {
            deck_modal_password(s_join_ssid, password_entered, NULL);
        }
    } else {
        if (net_saved_find(s_join_ssid, pass, sizeof(pass))) {
            join_connect(s_join_ssid, pass);
        } else {
            deck_modal_password(s_join_ssid, password_entered, NULL);
        }
    }
}

static void other_ssid_entered(const char *text, void *ud)
{
    (void)ud;
    if (text == NULL || text[0] == '\0') return;
    snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", text);
    join_selected(SEC_UNKNOWN);
}

static void network_picked(int index, void *ud)
{
    (void)ud;
    if (index < 0) return;
    if (index == s_ap_count) { /* "Other network..." */
        deck_modal_prompt("HIDDEN NETWORK", "", other_ssid_entered, NULL);
        return;
    }
    snprintf(s_join_ssid, sizeof(s_join_ssid), "%s", s_aps[index].ssid);
    join_selected(s_aps[index].secure ? SEC_LOCKED : SEC_OPEN);
}

static void scan_poll(lv_timer_t *t)
{
    if (!net_scan_done()) return;
    if (s_ui.scan_btn) {
        lv_label_set_text(lv_obj_get_child(s_ui.scan_btn, 0), s_ui.scan_btn_label ? s_ui.scan_btn_label : "JOIN");
        s_ui.scan_btn = NULL;
    }
    /* Do not clobber an active dialog (e.g. ADD/EDIT/REMOVE); wait until it closes. */
    if (deck_modal_active() || s_ui.modal != NULL) return;
    lv_timer_delete(t);
    s_ui.scan_poll = NULL;

    s_ap_count = (int)net_scan_results(s_aps, SCAN_SHOW);
    static char rows[SCAN_SHOW + 1][64];
    const char *items[SCAN_SHOW + 1];
    for (int i = 0; i < s_ap_count; i++) {
        int bars = s_aps[i].rssi > -55 ? 4 : s_aps[i].rssi > -65 ? 3 : s_aps[i].rssi > -75 ? 2 : 1;
        char pass[NET_PASS_MAX + 2] = "";
        bool saved = net_saved_find(s_aps[i].ssid, pass, sizeof(pass)) &&
                     (s_aps[i].secure ? pass[0] != '\0' : pass[0] == '\0');
        snprintf(rows[i], sizeof(rows[i]), "%-32.32s %-5s %.*s", s_aps[i].ssid,
                 saved ? "SAVED" : s_aps[i].secure ? "LOCK" : "OPEN", bars, "||||");
        items[i] = rows[i];
    }
    snprintf(rows[s_ap_count], sizeof(rows[0]), "Other network...");
    items[s_ap_count] = rows[s_ap_count];
    deck_modal_list("JOIN NETWORK", items, s_ap_count + 1, network_picked, NULL);
}

static void join_clicked(lv_event_t *e)
{
    lv_obj_t *btn       = lv_event_get_target_obj(e);
    const char *resting = (const char *)lv_event_get_user_data(e);
    if (s_ui.scan_poll) return;
    if (!net_scan_start()) {
        lv_label_set_text(lv_obj_get_child(btn, 0), "NO RADIO");
        return;
    }
    s_ui.scan_btn       = btn;
    s_ui.scan_btn_label = resting ? resting : "JOIN";
    lv_label_set_text(lv_obj_get_child(btn, 0), "SCANNING");
    s_ui.scan_poll = lv_timer_create(scan_poll, 100, NULL);
}

static void forget_confirmed(bool yes, void *ud)
{
    (void)ud;
    if (yes) net_forget();
}

static void forget_clicked(lv_event_t *e)
{
    (void)e;
    if (net_ssid()[0] == '\0') return;
    char msg[160];
    snprintf(msg, sizeof(msg),
             "Disconnect from %s? The deck will stop joining it on boot; its saved password stays in NETWORKS.",
             net_ssid());
    deck_modal_confirm("DISCONNECT", msg, "DISCONNECT", forget_confirmed, NULL);
}

static void tz_picked(int index, void *ud)
{
    (void)ud;
    if (index >= 0) hal_tz_set(index);
}

static void tz_clicked(lv_event_t *e)
{
    (void)e;
    static const char *names[32];
    int n = hal_tz_count();
    for (int i = 0; i < n && i < 32; i++) names[i] = hal_tz_name(i);
    deck_modal_list("TIMEZONE", names, n, tz_picked, NULL);
}

/* "KEY ........ value" row; returns the value label. */
static lv_obj_t *kv_row(lv_obj_t *parent, const char *key)
{
    lv_obj_t *r = deck_box(parent);
    lv_obj_set_width(r, LV_PCT(100));
    lv_obj_t *k = deck_label(r, g_font.mono_m, g_pal.dim, key);
    lv_obj_align(k, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *v = deck_label(r, g_font.mono_m, g_pal.text, "");
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, 0, 0);
    return v;
}

static void refresh_net(void)
{
    net_state_t st = net_state();
    lv_color_t c   = st == NET_CONNECTED ? g_pal.ok : st == NET_NO_RADIO ? g_pal.danger
                     : (st == NET_CONNECTING || st == NET_STARTING) ? g_pal.warn : g_pal.dim;
    lv_label_set_text(s_ui.net_state, net_state_name(st));
    lv_obj_set_style_text_color(s_ui.net_state, c, 0);
    lv_label_set_text(s_ui.net_ssid, net_ssid()[0] ? net_ssid() : "--");
    lv_label_set_text(s_ui.net_ip, net_ip()[0] ? net_ip() : "--");
    if (st == NET_CONNECTED) {
        lv_label_set_text_fmt(s_ui.net_signal, "%d dBm  %.*s", net_rssi(), net_bars(), "||||");
    } else {
        lv_label_set_text(s_ui.net_signal, "--");
    }
    lv_label_set_text(s_ui.tz_val, hal_tz_name(hal_tz_get()));
    lv_label_set_text(s_ui.ntp, net_time_synced() ? "NTP: SYNCED" : st == NET_CONNECTED ? "NTP: SYNCING"
                                                                                        : "NTP: WAITING FOR NETWORK");
    lv_obj_set_style_text_color(s_ui.ntp, net_time_synced() ? g_pal.ok : g_pal.dim, 0);
}

/* ---- NETWORKS: the saved Wi-Fi networks ---------------------------------- */

static lv_obj_t *small_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *ud);
static void      saved_connect_clicked(lv_event_t *e);
static void      saved_edit_clicked(lv_event_t *e);
static void      saved_remove_clicked(lv_event_t *e);

/* What the radio is doing with a saved network, for its row. */
static void saved_status(const net_saved_t *n, char *buf, size_t len, lv_color_t *color)
{
    net_state_t st = net_state();
    bool active    = net_ssid()[0] && strcmp(net_ssid(), n->ssid) == 0;
    const char *text;
    if (active && st == NET_CONNECTED) {
        text   = "CONNECTED";
        *color = g_pal.ok;
    } else if (active && (st == NET_CONNECTING || st == NET_STARTING)) {
        text   = "CONNECTING";
        *color = g_pal.warn;
    } else {
        text   = n->pass[0] ? "PASSWORD SAVED" : "OPEN NETWORK";
        *color = g_pal.dim;
    }
    snprintf(buf, len, "%s", text);
}

static void refresh_saved_status(void)
{
    for (int i = 0; i < s_ui.net_count; i++) {
        if (s_ui.net_status[i] == NULL) continue;
        char buf[32];
        lv_color_t c;
        saved_status(&s_ui.net_items[i], buf, sizeof(buf), &c);
        lv_label_set_text(s_ui.net_status[i], buf);
        lv_obj_set_style_text_color(s_ui.net_status[i], c, 0);
    }
}

/* Buttons leave the focus group before their rows are freed. */
static void drop_focus(lv_obj_t *obj)
{
    uint32_t n = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < n; i++) {
        lv_obj_t *c = lv_obj_get_child(obj, (int32_t)i);
        if (lv_obj_has_flag(c, LV_OBJ_FLAG_CLICK_FOCUSABLE)) lv_group_remove_obj(c);
        drop_focus(c);
    }
}

static void saved_row(int i)
{
    net_saved_t *n = &s_ui.net_items[i];
    lv_obj_t *row  = deck_box(s_ui.net_list);
    lv_obj_set_size(row, LV_PCT(100), 76);

    lv_obj_t *name = deck_label(row, g_font.disp_s, g_pal.text, n->ssid);
    lv_label_set_long_mode(name, LV_LABEL_LONG_DOT);
    lv_obj_set_width(name, 500);
    lv_obj_align(name, LV_ALIGN_TOP_LEFT, 8, 6);
    s_ui.net_status[i] = deck_label(row, g_font.mono_s, g_pal.dim, "");
    lv_obj_align(s_ui.net_status[i], LV_ALIGN_BOTTOM_LEFT, 8, -6);

    lv_obj_t *rm = small_button(row, "REMOVE", saved_remove_clicked, n);
    lv_obj_set_width(rm, 140);
    lv_obj_align(rm, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_flag(rm, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_t *ed = small_button(row, "EDIT", saved_edit_clicked, n);
    lv_obj_set_width(ed, 140);
    lv_obj_align_to(ed, rm, LV_ALIGN_OUT_LEFT_MID, -12, 0);
    lv_obj_add_flag(ed, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
    lv_obj_t *cn = small_button(row, "CONNECT", saved_connect_clicked, n);
    lv_obj_set_width(cn, 160);
    lv_obj_align_to(cn, ed, LV_ALIGN_OUT_LEFT_MID, -12, 0);
    lv_obj_add_flag(cn, LV_OBJ_FLAG_SCROLL_ON_FOCUS);
}

static void rebuild_saved(void)
{
    if (s_ui.net_list == NULL) return;
    drop_focus(s_ui.net_list);
    lv_obj_clean(s_ui.net_list);
    s_ui.net_count = (int)net_saved_list(s_ui.net_items, NET_SAVED_MAX);
    for (int i = 0; i < NET_SAVED_MAX; i++) s_ui.net_status[i] = NULL;
    if (s_ui.net_count == 0) {
        deck_label(s_ui.net_list, g_font.mono_m, g_pal.dim,
                   "Nothing saved yet. ADD a network, or SCAN & JOIN one nearby: a network joined once is remembered.");
    }
    for (int i = 0; i < s_ui.net_count; i++) saved_row(i);
    refresh_saved_status();
}

/* After a change made in a modal: rebuild, and focus ADD (the row that was
 * focused may be gone). */
static void saved_changed(void)
{
    rebuild_saved();
    if (s_ui.net_add) lv_group_focus_obj(s_ui.net_add);
}

static void refuse(const char *why)
{
    const char *cols[] = {why};
    deck_modal_info("NOT SAVED", cols, 1);
}

static bool fits_ssid(const char *text) { return strlen(text) <= NET_SSID_MAX; }

static void saved_connect_clicked(lv_event_t *e)
{
    const net_saved_t *n = lv_event_get_user_data(e);
    net_connect(n->ssid, n->pass);
    refresh_saved_status();
}

static bool is_boot_or_active(const char *ssid)
{
    if (net_ssid()[0] && strcmp(net_ssid(), ssid) == 0) return true;
    char boot[NET_SSID_MAX + 1] = "";
    return hal_cfg_get_str("wifi_ssid", boot, sizeof(boot)) && strcmp(boot, ssid) == 0;
}

static void saved_remove_answer(bool yes, void *ud)
{
    (void)ud;
    if (!yes) return;
    bool active = is_boot_or_active(s_ui.net_target);
    if (!net_saved_remove(s_ui.net_target)) {
        refuse("Could not remove network: settings storage write failed.");
        return;
    }
    if (active) net_forget();
    saved_changed();
}

static void saved_remove_clicked(lv_event_t *e)
{
    const net_saved_t *n = lv_event_get_user_data(e);
    snprintf(s_ui.net_target, sizeof(s_ui.net_target), "%s", n->ssid);
    char msg[128];
    snprintf(msg, sizeof(msg), "%s and its password are removed from the saved networks.", n->ssid);
    deck_modal_confirm_danger("REMOVE NETWORK", msg, "REMOVE", saved_remove_answer, NULL);
}

static void edit_password_entered(const char *text, void *ud)
{
    (void)ud;
    if (text == NULL) return;
    bool active = is_boot_or_active(s_ui.net_target);
    if (!net_saved_update(s_ui.net_target, s_ui.net_name, text)) {
        refuse("Not saved: duplicate name, password over 63 characters, or storage write failed.");
        return;
    }
    if (active) net_connect(s_ui.net_name, text); /* the deck is on it: rejoin with what was saved */
    saved_changed();
}

static void edit_name_entered(const char *text, void *ud)
{
    (void)ud;
    if (text == NULL || text[0] == '\0') return;
    if (!fits_ssid(text)) {
        refuse("Not saved: a network name is 32 characters at most.");
        return;
    }
    snprintf(s_ui.net_name, sizeof(s_ui.net_name), "%s", text);
    char pass[NET_PASS_MAX + 2] = "";
    net_saved_find(s_ui.net_target, pass, sizeof(pass));
    deck_modal_password_with("NETWORK PASSWORD", pass, edit_password_entered, NULL);
}

static void saved_edit_clicked(lv_event_t *e)
{
    const net_saved_t *n = lv_event_get_user_data(e);
    snprintf(s_ui.net_target, sizeof(s_ui.net_target), "%s", n->ssid);
    deck_modal_prompt("NETWORK NAME (SSID)", n->ssid, edit_name_entered, NULL);
}

static void add_password_entered(const char *text, void *ud)
{
    (void)ud;
    if (text == NULL) return;
    if (net_saved_find(s_ui.net_name, NULL, 0)) {
        refuse("Not saved: that network is already in the list. Use EDIT to change its password.");
        return;
    }
    if (!net_saved_upsert(s_ui.net_name, text)) {
        char why[160];
        snprintf(why, sizeof(why),
                 "Not saved: the list holds %d networks, passwords are %d characters at most, or storage write failed.",
                 NET_SAVED_MAX, NET_PASS_MAX);
        refuse(why);
        return;
    }
    saved_changed();
}

static void add_name_entered(const char *text, void *ud)
{
    (void)ud;
    if (text == NULL || text[0] == '\0') return;
    if (!fits_ssid(text)) {
        refuse("Not saved: a network name is 32 characters at most.");
        return;
    }
    if (net_saved_find(text, NULL, 0)) {
        refuse("Not saved: that network is already in the list. Use EDIT to change its password.");
        return;
    }
    snprintf(s_ui.net_name, sizeof(s_ui.net_name), "%s", text);
    deck_modal_password("NETWORK PASSWORD (EMPTY IF OPEN)", add_password_entered, NULL);
}

static void add_clicked(lv_event_t *e)
{
    (void)e;
    deck_modal_prompt("NETWORK NAME (SSID)", "", add_name_entered, NULL);
}

static void build_networks(lv_obj_t *page)
{
    lv_obj_t *list = column_panel(page, 0);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_row(list, 10, 0);
    /* Like APPLICATIONS: the list can outgrow the page. */
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    deck_section(list, "SAVED NETWORKS");

    lv_obj_t *bar = deck_box(list);
    lv_obj_set_width(bar, LV_PCT(100));
    lv_obj_set_flex_flow(bar, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(bar, 12, 0);
    s_ui.net_add = small_button(bar, "ADD", add_clicked, NULL);
    small_button(bar, "SCAN & JOIN", join_clicked, "SCAN & JOIN");

    s_ui.net_list = deck_box(list);
    lv_obj_set_width(s_ui.net_list, LV_PCT(100));
    lv_obj_set_height(s_ui.net_list, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_ui.net_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_ui.net_list, 8, 0);
    rebuild_saved();
}

/* ---- Firmware updates ---------------------------------------------------- */

static void install_confirmed(bool yes, void *ud)
{
    (void)ud;
    if (yes) deck_update_install();
}

static void offer_install(void)
{
    char msg[400];
        const char *notes = ota_notes();
    snprintf(msg, sizeof(msg), "Install v%s? The deck reboots when done.\n\n%.300s%s", ota_latest(), notes,
             strlen(notes) > 300 ? "..." : "");
    deck_modal_confirm("UPDATE", msg, "INSTALL", install_confirmed, NULL);
}

static void start_check(void)
{
    ota_state_t st = ota_state();
    if (st == OTA_CHECKING || st == OTA_DOWNLOADING || st == OTA_REBOOTING) return;
    s_ui.ota_want_install = true;
    ota_check(hal_cfg_get_i32("ota_beta", 0) != 0);
}

static void ota_clicked(lv_event_t *e)
{
    (void)e;
    if (ota_state() == OTA_AVAILABLE) {
        offer_install();
    } else {
        start_check();
    }
}

static void beta_changed(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target_obj(e), LV_STATE_CHECKED);
    hal_cfg_set_i32("ota_beta", on);
    start_check(); /* the channel changed, so what counts as latest did too */
}

static void refresh_ota(void)
{
    char buf[96];
    lv_color_t c = g_pal.dim;
    const char *btn = "CHECK";
    switch (ota_state()) {
        case OTA_IDLE:
            snprintf(buf, sizeof(buf), ota_pending_verify() ? "NEW BUILD: SELF-TEST RUNNING" : "RUNNING v%s",
                     ota_running());
            c = ota_pending_verify() ? g_pal.warn : g_pal.dim;
            break;
        case OTA_CHECKING:
            snprintf(buf, sizeof(buf), "CHECKING GITHUB...");
            c = g_pal.accent;
            break;
        case OTA_UP_TO_DATE:
            snprintf(buf, sizeof(buf), "UP TO DATE (v%s)", ota_running());
            c = g_pal.ok;
            break;
        case OTA_AVAILABLE:
            snprintf(buf, sizeof(buf), "v%s AVAILABLE", ota_latest());
            c   = g_pal.accent2;
            btn = "INSTALL";
            break;
        case OTA_DOWNLOADING:
            snprintf(buf, sizeof(buf), "DOWNLOADING %d%%", ota_progress());
            c = g_pal.accent;
            break;
        case OTA_REBOOTING: snprintf(buf, sizeof(buf), "REBOOTING..."); break;
        case OTA_ERROR:
            snprintf(buf, sizeof(buf), "%.80s", ota_error());
            c = g_pal.danger;
            break;
    }
    lv_label_set_text(s_ui.ota_status, buf);
    lv_obj_set_style_text_color(s_ui.ota_status, c, 0);
    lv_label_set_text(lv_obj_get_child_by_type(s_ui.ota_btn, 0, &lv_label_class), btn);

    /* One press: a check the user started goes straight to the install
     * dialog when it finds something. */
    ota_state_t st = ota_state();
    if (s_ui.ota_want_install && st != OTA_CHECKING) {
        s_ui.ota_want_install = false;
        if (st == OTA_AVAILABLE && !deck_modal_active()) offer_install();
    }
}

/* ---- Live info ----------------------------------------------------------- */

static void fmt_bytes(char *buf, size_t n, size_t used, size_t total)
{
    snprintf(buf, n, "%lu / %lu KB", (unsigned long)(used / 1024), (unsigned long)(total / 1024));
}

static void refresh(lv_timer_t *t)
{
    (void)t;
    hal_sysinfo_t si;
    hal_sysinfo(&si);
    char buf[64];

    lv_label_set_text(s_ui.info[INFO_BOARD], si.board);
    snprintf(buf, sizeof(buf), "%s @ %luMHz", si.chip, (unsigned long)si.cpu_mhz);
    lv_label_set_text(s_ui.info[INFO_CHIP], buf);
    fmt_bytes(buf, sizeof(buf), si.psram_total - si.psram_free, si.psram_total);
    lv_label_set_text(s_ui.info[INFO_PSRAM], buf);
    fmt_bytes(buf, sizeof(buf), si.heap_int_total - si.heap_int_free, si.heap_int_total);
    lv_label_set_text(s_ui.info[INFO_SRAM], buf);
    lv_label_set_text_fmt(s_ui.info[INFO_UPTIME], "%luh %02lum %02lus", (unsigned long)(si.uptime_s / 3600),
                          (unsigned long)(si.uptime_s / 60 % 60), (unsigned long)(si.uptime_s % 60));

    if (hal_kbd_present()) {
        lv_label_set_text_fmt(s_ui.info[INFO_KBD], "LINKED  FW 0x%02X", hal_kbd_fw_version());
    } else {
        lv_label_set_text(s_ui.info[INFO_KBD], "NOT DETECTED");
    }

    if (hal_sd_mounted()) {
        snprintf(buf, sizeof(buf), "SD %.1f / %.1f GB FREE", (double)hal_sd_free_bytes() / 1e9,
                 (double)hal_sd_total_bytes() / 1e9);
        lv_label_set_text(s_ui.info[INFO_SD], buf);
    } else {
        lv_label_set_text(s_ui.info[INFO_SD], "NO MEDIA");
    }

    hal_power_t p;
    hal_power_read(&p);
    if (!p.valid) {
        lv_label_set_text(s_ui.info[INFO_PWR], "NO SENSOR");
    } else if (p.percent < 0) {
        snprintf(buf, sizeof(buf), "USB  %.2fV", (double)p.volts);
        lv_label_set_text(s_ui.info[INFO_PWR], buf);
    } else {
        snprintf(buf, sizeof(buf), "%.2fV %+.0fmA %d%%%s", (double)p.volts, (double)(p.amps * 1000.0f), p.percent,
                 p.charging ? " CHG" : "");
        lv_label_set_text(s_ui.info[INFO_PWR], buf);
    }
    lv_label_set_text(s_ui.info[INFO_FW], "DECK//OS v" DECK_VERSION);
    /* Settings encryption is per device (eFuse key); update signing is built in. */
    lv_label_set_text(s_ui.info[INFO_SEC], hal_cfg_encrypted() ? "ENCRYPTED / SIGNED OTA" : "PLAIN / SIGNED OTA");

    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    lv_label_set_text_fmt(s_ui.clock_val, "%04d-%02d-%02d  %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1,
                          tm.tm_mday, tm.tm_hour, tm.tm_min);
    refresh_net();
    refresh_saved_status();
    refresh_ota();
}

/* ---- Module -------------------------------------------------------------- */

static lv_obj_t *small_button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = deck_button(parent, text, NULL);
    lv_obj_set_style_min_height(b, 46, 0);
    lv_obj_set_style_pad_ver(b, 8, 0);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

/* ---- APPLICATIONS -------------------------------------------------------- */

static lv_obj_t *s_app_desc[DECK_APP_MAX]; /* per registered app, for the save-failed note */

static void app_switch_changed(lv_event_t *e)
{
    lv_obj_t *sw  = lv_event_get_target_obj(e);
    size_t i      = (size_t)(uintptr_t)lv_event_get_user_data(e);
    deck_app_t *a = deck_app_get(i);
    bool on       = lv_obj_has_state(sw, LV_STATE_CHECKED);
    if (!deck_app_set_enabled(a, on)) {
        if (on) {
            lv_obj_remove_state(sw, LV_STATE_CHECKED);
        } else {
            lv_obj_add_state(sw, LV_STATE_CHECKED);
        }
        lv_label_set_text(s_app_desc[i], "Could not save. Try again.");
        lv_obj_set_style_text_color(s_app_desc[i], g_pal.warn, 0);
        return;
    }
    lv_label_set_text(s_app_desc[i], a->desc ? a->desc : "");
    lv_obj_set_style_text_color(s_app_desc[i], g_pal.dim, 0);
    if (!on && deck_shell_current() == a) deck_shell_home(); /* guards future callers */
}

static void app_row(lv_obj_t *list, size_t i, lv_obj_t **focus_sw)
{
    deck_app_t *a = deck_app_get(i);
    lv_obj_t *row = deck_box(list);
    lv_obj_set_size(row, LV_PCT(100), 64);
    lv_obj_t *ic = deck_label(row, g_font.icon_s, a->optional ? g_pal.accent : g_pal.dim, a->icon);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *nm = deck_label(row, g_font.disp_s, g_pal.text, a->name);
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 44, 6);
    s_app_desc[i] = deck_label(row, g_font.mono_s, g_pal.dim, a->desc ? a->desc : "");
    lv_obj_align(s_app_desc[i], LV_ALIGN_BOTTOM_LEFT, 44, -6);
    if (!a->optional) {
        lv_obj_t *c = deck_label(row, g_font.mono_s, g_pal.dim, "CORE");
        lv_obj_align(c, LV_ALIGN_RIGHT_MID, -10, 0);
        return;
    }
    lv_obj_t *sw = lv_switch_create(row);
    lv_obj_set_size(sw, 76, 38);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, -8, 0); /* room for the focus ring */
    if (deck_app_enabled(a)) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_set_style_outline_width(sw, 2, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_color(sw, g_pal.accent, LV_STATE_FOCUSED);
    lv_obj_set_style_outline_pad(sw, 4, LV_STATE_FOCUSED);
    lv_obj_add_event_cb(sw, app_switch_changed, LV_EVENT_VALUE_CHANGED, (void *)(uintptr_t)i);
    if (a == s_focus) *focus_sw = sw;
}

/* ---- WIRELESS TOOLS: NET TOOLS or SENTINEL, at the next restart ------------ */

static bool      s_wireless_booted, s_wireless_known; /* what this boot chose, read on the first visit */
static lv_obj_t *s_wireless_btn, *s_restart_btn;

static void wireless_show(void)
{
    bool sentinel = deck_wireless_sentinel();
    lv_label_set_text(lv_obj_get_child_by_type(s_wireless_btn, 0, &lv_label_class), sentinel ? "SENTINEL" : "NET TOOLS");
    if (sentinel == s_wireless_booted) lv_obj_add_flag(s_restart_btn, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_remove_flag(s_restart_btn, LV_OBJ_FLAG_HIDDEN);
}

static void wireless_clicked(lv_event_t *e)
{
    (void)e;
    hal_cfg_set_i32("wireless", deck_wireless_sentinel() ? 0 : 1);
    wireless_show();
}

static void restart_answer(bool yes, void *user)
{
    (void)user;
    if (yes) hal_restart();
}

static void restart_clicked(lv_event_t *e)
{
    (void)e;
    deck_modal_confirm_danger("RESTART THE DECK?", "The deck restarts now and comes back with the other wireless tools.", "RESTART",
                              restart_answer, NULL);
}

static void wireless_row(lv_obj_t *list)
{
    if (!s_wireless_known) {
        s_wireless_booted = deck_wireless_sentinel();
        s_wireless_known  = true;
    }
    lv_obj_t *row = deck_box(list);
    lv_obj_set_size(row, LV_PCT(100), 96);
    lv_obj_t *ic = deck_label(row, g_font.icon_s, g_pal.accent, ICON_WIRELESS);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *nm = deck_label(row, g_font.disp_s, g_pal.text, "WIRELESS TOOLS");
    lv_obj_align(nm, LV_ALIGN_TOP_LEFT, 44, 6);
    lv_obj_t *desc = deck_label(row, g_font.mono_s, g_pal.dim,
                                "NET TOOLS: Wi-Fi scan, ping, DNS, traceroute, LAN devices and a speed test on the deck's own Wi-Fi. "
                                "SENTINEL: the radio board suite, with those tools inside it. Takes effect when the deck restarts.");
    lv_obj_set_width(desc, 700);
    lv_label_set_long_mode(desc, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_align(desc, LV_ALIGN_BOTTOM_LEFT, 44, -4);
    s_wireless_btn = small_button(row, "NET TOOLS", wireless_clicked, NULL);
    lv_obj_set_width(s_wireless_btn, 160);
    lv_obj_align(s_wireless_btn, LV_ALIGN_RIGHT_MID, -8, 0);
    s_restart_btn = small_button(row, "RESTART", restart_clicked, NULL);
    lv_obj_align(s_restart_btn, LV_ALIGN_RIGHT_MID, -180, 0);
    wireless_show();
}

/* Core apps first, then the wireless choice, then optional apps in grid
 * order. Returns the switch to focus (the one SETTINGS was opened for), or
 * NULL. */
static lv_obj_t *build_applications(lv_obj_t *page)
{
    lv_obj_t *list = column_panel(page, 0);
    lv_obj_set_size(list, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_pad_row(list, 6, 0);
    /* deck_panel is not scrollable by default; the list outgrows the page. */
    lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    deck_section(list, "APPLICATIONS");
    lv_obj_t *focus_sw = NULL;
    for (int pass = 0; pass < 2; pass++) {
        if (pass == 1) wireless_row(list);
        for (size_t i = 0; i < deck_app_count() && i < DECK_APP_MAX; i++) {
            if (deck_app_get(i)->optional == (pass == 1)) app_row(list, i, &focus_sw);
        }
    }
    return focus_sw;
}

static void set_tab(int tab)
{
    s_tab = tab;
    for (int i = 0; i < TAB_COUNT; i++) {
        bool on = i == tab;
        if (on) {
            lv_obj_remove_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(s_pages[i], LV_OBJ_FLAG_HIDDEN);
        }
        deck_panel_set_outline(s_tab_btn[i], on ? g_pal.accent : g_pal.line);
    }
}

static void tab_clicked(lv_event_t *e) { set_tab((int)(intptr_t)lv_event_get_user_data(e)); }

void app_sys_open_applications(const deck_app_t *focus)
{
    s_tab   = TAB_APPS;
    s_focus = focus;
    if (!deck_shell_launch_from(&s_app, deck_home_apps())) { /* Back returns to APPS */
        s_tab   = TAB_SETTINGS; /* refused: the next Alt+S opens on SETTINGS */
        s_focus = NULL;
    }
}

static bool start(deck_app_t *self, lv_obj_t *parent)
{
    (void)self;
    s_ui = (sys_ui_t){0};

    lv_obj_t *outer = deck_box(parent);
    lv_obj_set_size(outer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_flex_flow(outer, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(outer, 24, 0);
    lv_obj_set_style_pad_top(outer, 10, 0);
    lv_obj_set_style_pad_row(outer, 10, 0);

    lv_obj_t *tabs = deck_box(outer);
    lv_obj_set_size(tabs, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(tabs, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(tabs, 12, 0);
    s_tab_btn[TAB_SETTINGS] = small_button(tabs, "SETTINGS", tab_clicked, (void *)TAB_SETTINGS);
    s_tab_btn[TAB_NETWORKS] = small_button(tabs, "NETWORKS", tab_clicked, (void *)TAB_NETWORKS);
    s_tab_btn[TAB_APPS]     = small_button(tabs, "APPLICATIONS", tab_clicked, (void *)TAB_APPS);
    for (int i = 0; i < TAB_COUNT; i++) lv_obj_set_style_min_height(s_tab_btn[i], 42, 0);

    lv_obj_t *root = deck_box(outer);
    lv_obj_set_width(root, LV_PCT(100));
    lv_obj_set_flex_grow(root, 1);
    lv_obj_set_flex_flow(root, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(root, 20, 0);
    s_pages[TAB_SETTINGS] = root;
    s_pages[TAB_NETWORKS] = deck_box(outer);
    lv_obj_set_width(s_pages[TAB_NETWORKS], LV_PCT(100));
    lv_obj_set_flex_grow(s_pages[TAB_NETWORKS], 1);
    s_pages[TAB_APPS] = deck_box(outer);
    lv_obj_set_width(s_pages[TAB_APPS], LV_PCT(100));
    lv_obj_set_flex_grow(s_pages[TAB_APPS], 1);

    /* ---- DISPLAY ---- */
    lv_obj_t *left = column_panel(root, 372);
    lv_obj_set_style_pad_row(left, 6, 0); /* seven rows plus the accent grid, under the tab row */
    deck_section(left, "DISPLAY");

    lv_obj_t *row = setting_row(left, ICON_BRIGHTNESS, "BRIGHTNESS");
    s_ui.bright_val = deck_label(row, g_font.mono_m, g_pal.accent, "");
    lv_obj_align(s_ui.bright_val, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_t *slider = lv_slider_create(left);
    lv_obj_set_width(slider, LV_PCT(92));
    lv_obj_set_style_margin_left(slider, 10, 0);
    lv_obj_set_style_margin_bottom(slider, 8, 0);
    lv_slider_set_range(slider, 10, 100);
    int32_t bright = hal_cfg_get_i32("bright", 80);
    lv_slider_set_value(slider, bright, LV_ANIM_OFF);
    lv_label_set_text_fmt(s_ui.bright_val, "%ld%%", (long)bright);
    lv_obj_add_event_cb(slider, bright_changed, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(slider, bright_changed, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(slider, bright_changed, LV_EVENT_DEFOCUSED, NULL);

    row = setting_row(left, ICON_MONITOR, "SCANLINES");
    add_switch(row, hal_cfg_get_i32("scan", 1) != 0, scan_changed);
    row = setting_row(left, ICON_CHIP, "BOOT POST");
    add_switch(row, hal_cfg_get_i32("boot", 1) != 0, boot_changed);

    row = setting_row(left, ICON_KEYBOARD, "KBD LIGHT");
    int kbd_level = (int)hal_cfg_get_i32("kbd_led", 1);
    if (kbd_level < 0 || kbd_level > 2) kbd_level = 1;
    lv_obj_t *kb = small_button(row, s_kbd_names[kbd_level], kbd_led_clicked, NULL);
    lv_obj_set_width(kb, 100);
    lv_obj_align(kb, LV_ALIGN_RIGHT_MID, 0, 0);
    row = setting_row(left, ICON_PALETTE, "KBD THEME COLOR");
    add_switch(row, hal_cfg_get_i32("kbd_theme", 0) != 0, kbd_theme_changed);
    /* Screen timeout (a drifting clock after this long idle, then sleep) and
     * sleep now, which is also Alt+0 or a tap on the clock. One row: the
     * column has no room for two. */
    row = setting_row(left, ICON_CLOCK, "SAVER");
    lv_obj_t *sl = small_button(row, "SLEEP", sleep_clicked, NULL);
    lv_obj_set_width(sl, 96);
    lv_obj_align(sl, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_t *sv = small_button(row, "", saver_clicked, NULL);
    lv_obj_set_width(sv, 96);
    lv_obj_align_to(sv, sl, LV_ALIGN_OUT_LEFT_MID, -10, 0);
    saver_label(sv, deck_saver_timeout());

    deck_section(left, "ACCENT");
    lv_obj_t *sw = deck_box(left);
    lv_obj_set_width(sw, LV_PCT(100));
    lv_obj_set_flex_flow(sw, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(sw, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(sw, 12, 0);
    for (int i = 0; i < DECK_ACCENT_COUNT; i++) {
        lv_obj_t *b = deck_panel(sw, DECK_CUT_BR, 12);
        lv_obj_set_size(b, 150, 58);
        lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
        deck_panel_set_outline(b, deck_theme_accent_color(i));
        if (i == deck_theme_accent()) {
            lv_obj_add_state(b, LV_STATE_CHECKED);
            deck_panel_set_fill(b, g_pal.panel_hi);
        }
        lv_obj_t *bar = lv_obj_create(b);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 110, 5);
        lv_obj_set_style_bg_color(bar, deck_theme_accent_color(i), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 12);
        lv_obj_t *l = deck_label(b, g_font.mono_s, deck_theme_accent_color(i), deck_theme_accent_name(i));
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -8);
        lv_obj_add_event_cb(b, accent_clicked, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_group_add_obj(deck_input_group(), b);
    }

    /* ---- NETWORK + TIME ---- */
    lv_obj_t *mid = column_panel(root, 392);
    lv_obj_set_style_pad_row(mid, 10, 0);
    deck_section(mid, "NETWORK");
    s_ui.net_state  = deck_label(mid, g_font.disp_m, g_pal.dim, "");
    s_ui.net_ssid   = kv_row(mid, "SSID");
    s_ui.net_ip     = kv_row(mid, "IP");
    s_ui.net_signal = kv_row(mid, "SIGNAL");
    lv_obj_t *nb = deck_box(mid);
    lv_obj_set_width(nb, LV_PCT(100));
    lv_obj_set_flex_flow(nb, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(nb, 12, 0);
    lv_obj_set_style_margin_top(nb, 4, 0);
    s_ui.join_btn = small_button(nb, "JOIN", join_clicked, "JOIN");
    small_button(nb, "DISCONNECT", forget_clicked, NULL);

    lv_obj_t *ts = deck_section(mid, "TIME");
    lv_obj_set_style_margin_top(ts, 8, 0);
    lv_obj_t *tzr = deck_box(mid);
    lv_obj_set_width(tzr, LV_PCT(100));
    s_ui.tz_val = deck_label(tzr, g_font.mono_m, g_pal.text, "");
    lv_obj_align(s_ui.tz_val, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *zb = small_button(tzr, "ZONE", tz_clicked, NULL);
    lv_obj_align(zb, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_t *clk = deck_box(mid);
    lv_obj_set_width(clk, LV_PCT(100));
    s_ui.clock_val = deck_label(clk, g_font.mono_m, g_pal.text, "");
    lv_obj_align(s_ui.clock_val, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *set = small_button(clk, "SET", open_clock_modal, parent);
    lv_obj_align(set, LV_ALIGN_RIGHT_MID, 0, 0);
    s_ui.ntp = deck_label(mid, g_font.mono_s, g_pal.dim, "");

    /* ---- STYLE ---- */
    lv_obj_t *ss = deck_section(mid, "STYLE");
    lv_obj_set_style_margin_top(ss, 8, 0);
    lv_obj_t *str = deck_box(mid);
    lv_obj_set_width(str, LV_PCT(100));
    lv_obj_t *stl = deck_label(str, g_font.mono_m, g_pal.text, "HOME TILES");
    lv_obj_align(stl, LV_ALIGN_LEFT_MID, 0, 0);
    int style   = (int)hal_cfg_get_i32("tile_style", 0);
    lv_obj_t *sb = small_button(str, s_style_names[(style >= 0 && style < 3) ? style : 0], style_clicked, NULL);
    lv_obj_align(sb, LV_ALIGN_RIGHT_MID, 0, 0);

    /* ---- SYSTEM ---- */
    lv_obj_t *right = column_panel(root, 0);
    lv_obj_set_flex_grow(right, 1);
    lv_obj_set_style_pad_row(right, 8, 0);
    deck_section(right, "SYSTEM");
    for (int i = 0; i < INFO_COUNT; i++) s_ui.info[i] = kv_row(right, s_info_keys[i]);

    lv_obj_t *us = deck_section(right, "UPDATE");
    lv_obj_set_style_margin_top(us, 10, 0);
    s_ui.ota_status = deck_label(right, g_font.mono_m, g_pal.dim, "");
    lv_obj_t *urow  = deck_box(right);
    lv_obj_set_width(urow, LV_PCT(100));
    s_ui.ota_btn = small_button(urow, "CHECK", ota_clicked, NULL);
    lv_obj_align(s_ui.ota_btn, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *bl = deck_label(urow, g_font.mono_s, g_pal.dim, "BETA");
    lv_obj_align(bl, LV_ALIGN_RIGHT_MID, -90, 0);
    add_switch(urow, hal_cfg_get_i32("ota_beta", 0) != 0, beta_changed);

    build_networks(s_pages[TAB_NETWORKS]);
    lv_obj_t *focus_sw = build_applications(s_pages[TAB_APPS]);

    refresh(NULL);
    s_ui.timer = lv_timer_create(refresh, 1000, NULL);
    set_tab(s_tab);
    if (s_tab == TAB_APPS && focus_sw) {
        lv_obj_scroll_to_view_recursive(focus_sw, LV_ANIM_OFF);
        lv_group_focus_obj(focus_sw);
    } else {
        lv_group_focus_obj(s_tab == TAB_APPS ? s_tab_btn[TAB_APPS] : slider);
    }
    s_focus = NULL;
    return true;
}

static void stop(deck_app_t *self)
{
    (void)self;
    if (s_ui.timer) lv_timer_delete(s_ui.timer);
    if (s_ui.scan_poll) lv_timer_delete(s_ui.scan_poll);
    s_ui = (sys_ui_t){0};
    s_tab = TAB_SETTINGS; /* next visit opens on SETTINGS */
}

static bool on_key(deck_app_t *self, const deck_key_t *k)
{
    (void)self;
    if (s_ui.modal && k->code == HID_ESC) {
        modal_close();
        return true;
    }
    return false;
}

static deck_app_t s_app = {
    .name     = "SETTINGS",
    .tagline  = "DECK CONFIG",
    .icon     = ICON_COG,
    .eta      = NULL,
    .hotkey   = HID_LETTER('S'),
    .id       = "sys",
    .desc     = "Display, network, time, updates",
    .on_start = start,
    .on_stop  = stop,
    .on_key   = on_key,
};

deck_app_t *app_sys(void) { return &s_app; }
